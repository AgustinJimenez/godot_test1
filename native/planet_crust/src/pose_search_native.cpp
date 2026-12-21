#include "pose_search_native.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/quaternion.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace godot;

namespace {

inline Vector2 turn_to_character(const Vector2 &p_world, double p_yaw) { // world (x, z) -> the frame whose +z is the heading
	const double c = std::cos(p_yaw), s = std::sin(p_yaw);
	return Vector2(p_world.x * c - p_world.y * s, p_world.x * s + p_world.y * c);
}

inline double shortest_angle(double p_from, double p_to) { // signed, in (-pi, pi]
	double d = std::fmod(p_to - p_from, Math_TAU);
	if (d > Math_PI) {
		d -= Math_TAU;
	} else if (d < -Math_PI) {
		d += Math_TAU;
	}
	return d;
}

inline Vector2 turn_to_world(const Vector2 &p_local, double p_yaw) {
	const double c = std::cos(p_yaw), s = std::sin(p_yaw);
	return Vector2(p_local.x * c + p_local.y * s, -p_local.x * s + p_local.y * c);
}

} // namespace

// ---------------------------------------------------------------- database

void PoseSearchDatabase::track_indices(const Ref<Animation> &p_anim, std::vector<BoneTrack> &r_tracks) const {
	r_tracks.assign(bone_count, BoneTrack());
	for (int t = 0; t < p_anim->get_track_count(); t++) {
		const Animation::TrackType type = p_anim->track_get_type(t);
		if (type != Animation::TYPE_POSITION_3D && type != Animation::TYPE_ROTATION_3D) {
			continue;
		}
		const String bone = p_anim->track_get_path(t).get_concatenated_subnames();
		for (int b = 0; b < bone_count; b++) {
			if (bone_names[b] == bone) {
				if (type == Animation::TYPE_POSITION_3D) {
					r_tracks[b].position = t;
				} else {
					r_tracks[b].rotation = t;
				}
				break;
			}
		}
	}
}

void PoseSearchDatabase::sample_local(const Ref<Animation> &p_anim, const std::vector<BoneTrack> &p_tracks, double p_time, std::vector<Transform3D> &r_local) const {
	r_local.resize(bone_count);
	for (int b = 0; b < bone_count; b++) {
		Vector3 origin = bone_rest[b].origin;
		Quaternion rotation = bone_rest[b].basis.get_rotation_quaternion();
		if (p_tracks[b].position >= 0) {
			origin = p_anim->position_track_interpolate(p_tracks[b].position, p_time);
		}
		if (p_tracks[b].rotation >= 0) {
			rotation = p_anim->rotation_track_interpolate(p_tracks[b].rotation, p_time);
		}
		r_local[b] = Transform3D(Basis(rotation), origin);
	}
}

void PoseSearchDatabase::forward_kinematics(const std::vector<Transform3D> &p_local, std::vector<Transform3D> &r_global) const {
	r_global.resize(bone_count);
	// bones are stored parent-first in a Godot skeleton, but do not rely on it: resolve in passes
	std::vector<char> done(bone_count, 0);
	int remaining = bone_count;
	for (int guard = 0; remaining > 0 && guard < bone_count + 1; guard++) {
		for (int b = 0; b < bone_count; b++) {
			if (done[b]) {
				continue;
			}
			const int parent = bone_parent[b];
			if (parent < 0) {
				r_global[b] = p_local[b];
			} else if (done[parent]) {
				r_global[b] = r_global[parent] * p_local[b];
			} else {
				continue;
			}
			done[b] = 1;
			remaining--;
		}
	}
}

Error PoseSearchDatabase::setup(Skeleton3D *p_skeleton, const Dictionary &p_roles) {
	ERR_FAIL_NULL_V(p_skeleton, ERR_INVALID_PARAMETER);
	bone_count = p_skeleton->get_bone_count();
	bone_names.assign(bone_count, String());
	bone_parent.assign(bone_count, -1);
	bone_rest.assign(bone_count, Transform3D());
	for (int b = 0; b < bone_count; b++) {
		bone_names[b] = p_skeleton->get_bone_name(b);
		bone_parent[b] = p_skeleton->get_bone_parent(b);
		bone_rest[b] = p_skeleton->get_bone_rest(b);
	}
	const char *keys[] = { "Hips", "LeftUpLeg", "RightUpLeg", "LeftFoot", "RightFoot", "LeftHand", "RightHand" };
	int found[7];
	for (int i = 0; i < 7; i++) {
		found[i] = p_roles.has(keys[i]) ? p_skeleton->find_bone(String(p_roles[keys[i]])) : -1;
		ERR_FAIL_COND_V_MSG(found[i] < 0, ERR_INVALID_PARAMETER, String("PoseSearchDatabase.setup: role ") + keys[i] + " is not a bone of the skeleton");
	}
	hips = found[0];
	up_leg[0] = found[1];
	up_leg[1] = found[2];
	for (int i = 0; i < BODIES; i++) {
		body[i] = found[3 + i];
	}
	clips.clear();
	rows.clear();
	row_clip.clear();
	row_frame.clear();
	row_valid.clear();
	built = false;
	ready = true;
	return OK;
}

int PoseSearchDatabase::find_clip(const String &p_name) const {
	for (int i = 0; i < (int)clips.size(); i++) {
		if (clips[i].name == p_name) {
			return i;
		}
	}
	return -1;
}

int PoseSearchDatabase::add_clip(const String &p_name, const Ref<Animation> &p_animation, bool p_loop, const PackedStringArray &p_tags, double p_cost_bias) {
	ERR_FAIL_COND_V_MSG(!ready, -1, "PoseSearchDatabase.add_clip: call setup first");
	ERR_FAIL_COND_V(p_animation.is_null(), -1);
	Clip c;
	c.name = p_name;
	c.animation = p_animation;
	c.loop = p_loop;
	c.tags = p_tags;
	c.cost_bias = p_cost_bias;
	const double length = p_animation->get_length();
	ERR_FAIL_COND_V_MSG(length < 0.2, -1, "PoseSearchDatabase.add_clip: clip too short");
	c.frames = p_loop ? std::max(2, (int)std::round(length * c.fps)) : (int)std::floor(length * c.fps) + 1;
	clips.push_back(c);
	built = false;
	return (int)clips.size() - 1;
}

void PoseSearchDatabase::build() {
	ERR_FAIL_COND_MSG(!ready, "PoseSearchDatabase.build: call setup first");
	rows.clear();
	row_clip.clear();
	row_frame.clear();
	row_valid.clear();
	for (int ci = 0; ci < (int)clips.size(); ci++) {
		Clip &c = clips[ci];
		std::vector<BoneTrack> tracks;
		track_indices(c.animation, tracks);
		const int n = c.frames;
		std::vector<Vector3> world(n * (BODIES + 1)); // the four bodies and the hips, per frame
		c.root.assign(n, Vector2());
		c.yaw.assign(n, 0.0);
		std::vector<Transform3D> local, global;
		double previous_yaw = 0.0;
		for (int f = 0; f < n; f++) {
			double t = f / c.fps;
			if (!c.loop) {
				t = std::min(t, (double)c.animation->get_length());
			}
			sample_local(c.animation, tracks, t, local);
			forward_kinematics(local, global);
			for (int b = 0; b < BODIES; b++) {
				world[f * (BODIES + 1) + b] = global[body[b]].origin;
			}
			const Vector3 hip_point = global[hips].origin;
			world[f * (BODIES + 1) + BODIES] = hip_point;
			c.root[f] = Vector2(hip_point.x, hip_point.z);
			const Vector3 left = global[up_leg[0]].origin - global[up_leg[1]].origin;
			const double fx = -left.z, fz = left.x; // forward = left x up
			double yaw = std::atan2(fx, fz);
			if (f > 0) {
				while (yaw - previous_yaw > Math_PI) {
					yaw -= Math_TAU;
				}
				while (yaw - previous_yaw < -Math_PI) {
					yaw += Math_TAU;
				}
			}
			c.yaw[f] = yaw;
			previous_yaw = yaw;
		}
		c.first_row = (int)row_clip.size();
		const double dt = 1.0 / c.fps;
		// frame access with the loop's wrap (the travel of a loop adds up) or the clip's ends held
		auto wrap_index = [&](int f, int &r_loops) {
			r_loops = 0;
			if (c.loop) {
				r_loops = (int)std::floor((double)f / n);
				return f - r_loops * n;
			}
			return std::clamp(f, 0, n - 1);
		};
		const Vector2 loop_travel = c.loop ? (c.root[n - 1] - c.root[0]) * ((double)n / (n - 1)) : Vector2();
		const double loop_turn = c.loop ? (c.yaw[n - 1] - c.yaw[0]) * ((double)n / (n - 1)) : 0.0;
		auto root_of = [&](int f) {
			int k;
			const int i = wrap_index(f, k);
			return c.root[i] + loop_travel * k;
		};
		auto yaw_of = [&](int f) {
			int k;
			const int i = wrap_index(f, k);
			return c.yaw[i] + loop_turn * k;
		};
		auto world_of = [&](int f, int b) {
			int k;
			const int i = wrap_index(f, k);
			Vector3 p = world[i * (BODIES + 1) + b];
			p.x += loop_travel.x * k;
			p.z += loop_travel.y * k;
			return p;
		};
		for (int f = 0; f < n; f++) {
			float feature[DIMS];
			int d = 0;
			const double yaw = c.yaw[f];
			const Vector2 root = c.root[f];
			// pose positions
			for (int b = 0; b < BODIES; b++) {
				const Vector3 p = world_of(f, b);
				const Vector2 rel = turn_to_character(Vector2(p.x - root.x, p.z - root.y), yaw);
				feature[d++] = rel.x;
				feature[d++] = p.y;
				feature[d++] = rel.y;
			}
			feature[d++] = world_of(f, BODIES).y;
			// pose velocities relative to the body's own travel
			const Vector2 root_velocity = (root_of(f + 1) - root_of(f - 1)) / (2.0 * dt);
			for (int b = 0; b < BODIES; b++) {
				const Vector3 v = (world_of(f + 1, b) - world_of(f - 1, b)) / (2.0 * dt);
				const Vector2 rel = turn_to_character(Vector2(v.x, v.z) - root_velocity, yaw);
				feature[d++] = rel.x;
				feature[d++] = v.y;
				feature[d++] = rel.y;
			}
			feature[d++] = (world_of(f + 1, BODIES).y - world_of(f - 1, BODIES).y) / (2.0 * dt);
			// trajectory
			const Vector2 vel_char = turn_to_character(root_velocity, yaw);
			feature[d++] = vel_char.x;
			feature[d++] = vel_char.y;
			const int past = (int)std::round(PAST_TIME * c.fps);
			Vector2 past_rel = turn_to_character(root_of(f + past) - root_of(f), yaw);
			feature[d++] = past_rel.x;
			feature[d++] = past_rel.y;
			double future_yaw_delta[FUTURE];
			for (int i = 0; i < FUTURE; i++) {
				const int ft = f + (int)std::round(FUTURE_TIME[i] * c.fps);
				const Vector2 rel = turn_to_character(root_of(ft) - root_of(f), yaw);
				feature[d++] = rel.x;
				feature[d++] = rel.y;
				future_yaw_delta[i] = yaw_of(ft) - yaw_of(f);
			}
			for (int i = 0; i < FUTURE; i++) {
				feature[d++] = std::sin(future_yaw_delta[i]);
				feature[d++] = std::cos(future_yaw_delta[i]);
			}
			for (int i = 0; i < DIMS; i++) {
				rows.push_back(feature[i]);
			}
			row_clip.push_back(ci);
			row_frame.push_back(f);
			row_valid.push_back(c.loop || f <= n - 1 - 6 ? 1 : 0);
		}
	}
	// normalisation: each group by its own standard deviation (over the valid rows), so the weights mean something
	const int row_count = (int)row_clip.size();
	for (Group &g : groups) {
		double sum = 0.0;
		long count = 0;
		for (int d = g.begin; d < g.begin + g.count; d++) {
			double mean = 0.0;
			int valid = 0;
			for (int r = 0; r < row_count; r++) {
				if (row_valid[r]) {
					mean += rows[(size_t)r * DIMS + d];
					valid++;
				}
			}
			mean /= std::max(valid, 1);
			for (int r = 0; r < row_count; r++) {
				if (row_valid[r]) {
					const double v = rows[(size_t)r * DIMS + d] - mean;
					sum += v * v;
					count++;
				}
			}
		}
		g.scale = std::max(std::sqrt(sum / std::max<long>(count, 1)), 1e-3);
	}
	built = true;
}

void PoseSearchDatabase::set_group_weight(const String &p_group, double p_weight) {
	const char *names[] = { "pose", "pose_velocity", "velocity", "trajectory", "heading" };
	for (int i = 0; i < 5; i++) {
		if (p_group == names[i]) {
			groups[i].weight = p_weight;
			return;
		}
	}
	ERR_PRINT("PoseSearchDatabase.set_group_weight: groups are pose, pose_velocity, velocity, trajectory, heading");
}

double PoseSearchDatabase::get_group_weight(const String &p_group) const {
	const char *names[] = { "pose", "pose_velocity", "velocity", "trajectory", "heading" };
	for (int i = 0; i < 5; i++) {
		if (p_group == names[i]) {
			return groups[i].weight;
		}
	}
	return 0.0;
}

bool PoseSearchDatabase::clip_allowed(int p_clip, const PackedStringArray &p_tags) const {
	if (p_tags.size() == 0) {
		return true;
	}
	if (p_clip < 0 || p_clip >= (int)clips.size()) {
		return false;
	}
	for (const String &tag : clips[p_clip].tags) {
		if (p_tags.has(tag)) {
			return true;
		}
	}
	return false;
}

int PoseSearchDatabase::row_of(int p_clip, double p_time) const {
	if (p_clip < 0 || p_clip >= (int)clips.size()) {
		return -1;
	}
	const Clip &c = clips[p_clip];
	int f = (int)std::round(p_time * c.fps);
	f = c.loop ? ((f % c.frames) + c.frames) % c.frames : std::clamp(f, 0, c.frames - 1);
	return c.first_row + f;
}

Vector2 PoseSearchDatabase::root_at(int p_clip, double p_time) const {
	const Clip &c = clips[p_clip];
	const int n = c.frames;
	const double frame = p_time * c.fps;
	const Vector2 loop_travel = c.loop ? (c.root[n - 1] - c.root[0]) * ((double)n / (n - 1)) : Vector2();
	const int loops = c.loop ? (int)std::floor(frame / n) : 0;
	double local = c.loop ? frame - loops * n : std::clamp(frame, 0.0, (double)(n - 1));
	int i0 = (int)std::floor(local);
	const double frac = local - i0;
	int i1 = i0 + 1;
	if (c.loop) {
		i0 %= n;
		i1 %= n;
	} else {
		i0 = std::min(i0, n - 1);
		i1 = std::min(i1, n - 1);
	}
	Vector2 p = c.root[i0].lerp(c.root[i1], frac);
	if (c.loop && i1 < i0) { // interpolating across the wrap
		p = c.root[i0].lerp(c.root[0] + loop_travel, frac);
	}
	return p + loop_travel * loops;
}

double PoseSearchDatabase::yaw_at(int p_clip, double p_time) const {
	const Clip &c = clips[p_clip];
	const int n = c.frames;
	const double frame = p_time * c.fps;
	const double loop_turn = c.loop ? (c.yaw[n - 1] - c.yaw[0]) * ((double)n / (n - 1)) : 0.0;
	const int loops = c.loop ? (int)std::floor(frame / n) : 0;
	double local = c.loop ? frame - loops * n : std::clamp(frame, 0.0, (double)(n - 1));
	int i0 = (int)std::floor(local);
	const double frac = local - i0;
	int i1 = i0 + 1;
	if (c.loop) {
		i0 %= n;
		i1 %= n;
	} else {
		i0 = std::min(i0, n - 1);
		i1 = std::min(i1, n - 1);
	}
	double a = c.yaw[i0];
	double b = c.yaw[i1];
	if (c.loop && i1 < i0) {
		b = c.yaw[0] + loop_turn;
	}
	return a + (b - a) * frac + loop_turn * loops;
}

Dictionary PoseSearchDatabase::predict_trajectory(const Vector2 &p_velocity, const Vector2 &p_wanted_velocity, double p_yaw, double p_wanted_yaw, double p_velocity_halflife, double p_yaw_halflife) const {
	const double dt = 1.0 / 60.0;
	const double kv = 1.0 - std::exp(-0.6931471805599453 * dt / std::max(p_velocity_halflife, 1e-3));
	const double ky = 1.0 - std::exp(-0.6931471805599453 * dt / std::max(p_yaw_halflife, 1e-3));
	Vector2 v = p_velocity;
	Vector2 pos;
	double yaw = p_yaw;
	PackedVector2Array out_pos, out_dir;
	out_pos.resize(FUTURE);
	out_dir.resize(FUTURE);
	double t = 0.0;
	int next = 0;
	while (next < FUTURE) {
		t += dt;
		v += (p_wanted_velocity - v) * kv;
		yaw += shortest_angle(yaw, p_wanted_yaw) * ky; // the shortest way round
		pos += v * dt;
		if (t >= FUTURE_TIME[next] - 1e-6) {
			out_pos[next] = turn_to_character(pos, p_yaw);
			const double delta = yaw - p_yaw;
			out_dir[next] = Vector2(std::sin(delta), std::cos(delta));
			next++;
		}
	}
	Dictionary r;
	const Vector2 vel_char = turn_to_character(p_velocity, p_yaw);
	r["vel"] = vel_char;
	r["past"] = vel_char * PAST_TIME;
	r["pos"] = out_pos;
	r["dir"] = out_dir;
	return r;
}

Dictionary PoseSearchDatabase::search(int p_clip, double p_time, const Dictionary &p_desired, const PackedStringArray &p_tags, double p_exclude_seconds) const {
	Dictionary result;
	ERR_FAIL_COND_V_MSG(!built, result, "PoseSearchDatabase.search: call build first");
	const int row_count = (int)row_clip.size();
	if (row_count == 0) {
		return result;
	}
	int base = row_of(p_clip, p_time);
	if (base < 0) {
		base = 0;
	}
	float query[DIMS];
	for (int d = 0; d < POSE_POS + POSE_VEL; d++) {
		query[d] = rows[(size_t)base * DIMS + d];
	}
	int d = POSE_POS + POSE_VEL;
	const Vector2 vel = p_desired.get("vel", Vector2());
	const Vector2 past = p_desired.get("past", Vector2());
	const PackedVector2Array pos = p_desired.get("pos", PackedVector2Array());
	const PackedVector2Array dir = p_desired.get("dir", PackedVector2Array());
	ERR_FAIL_COND_V_MSG(pos.size() < FUTURE || dir.size() < FUTURE, result, "PoseSearchDatabase.search: desired needs vel, past, pos and dir (one per FUTURE sample) (predict_trajectory makes it)");
	query[d++] = vel.x;
	query[d++] = vel.y;
	query[d++] = past.x;
	query[d++] = past.y;
	for (int i = 0; i < FUTURE; i++) {
		query[d++] = pos[i].x;
		query[d++] = pos[i].y;
	}
	for (int i = 0; i < FUTURE; i++) {
		query[d++] = dir[i].x;
		query[d++] = dir[i].y;
	}
	double inverse[5];
	for (int g = 0; g < 5; g++) {
		inverse[g] = groups[g].weight / (groups[g].scale * groups[g].scale * groups[g].count);
	}
	auto cost_of = [&](int r, double &r_pose, double &r_traj) {
		const float *x = &rows[(size_t)r * DIMS];
		double total = 0.0;
		r_pose = 0.0;
		r_traj = 0.0;
		for (int g = 0; g < 5; g++) {
			double sum = 0.0;
			for (int k = groups[g].begin; k < groups[g].begin + groups[g].count; k++) {
				const double diff = query[k] - x[k];
				sum += diff * diff;
			}
			sum *= inverse[g];
			(g < 2 ? r_pose : r_traj) += sum;
			total += sum;
		}
		return total + clips[row_clip[r]].cost_bias;
	};
	double continuing_pose = 0.0, continuing_traj = 0.0;
	const double continuing = p_clip >= 0 ? cost_of(base, continuing_pose, continuing_traj) : 1e9;
	int best = -1;
	double best_cost = std::numeric_limits<double>::max(), best_pose = 0.0, best_traj = 0.0;
	const bool filter = p_tags.size() > 0;
	std::vector<char> clip_ok(clips.size(), 1);
	if (filter) {
		for (size_t i = 0; i < clips.size(); i++) {
			bool any = false;
			for (const String &tag : clips[i].tags) {
				if (p_tags.has(tag)) {
					any = true;
					break;
				}
			}
			clip_ok[i] = any ? 1 : 0;
		}
	}
	for (int r = 0; r < row_count; r++) {
		if (!row_valid[r] || !clip_ok[row_clip[r]]) {
			continue;
		}
		if (row_clip[r] == p_clip && p_exclude_seconds > 0.0) {
			const Clip &c = clips[p_clip];
			double diff = std::abs(row_frame[r] - p_time * c.fps) / c.fps;
			if (c.loop) {
				const double length = c.frames / c.fps;
				diff = std::min(diff, length - diff);
			}
			if (diff < p_exclude_seconds) {
				continue;
			}
		}
		double pose_cost, traj_cost;
		const double cost = cost_of(r, pose_cost, traj_cost);
		if (cost < best_cost) {
			best_cost = cost;
			best = r;
			best_pose = pose_cost;
			best_traj = traj_cost;
		}
	}
	if (best < 0) {
		return result;
	}
	result["clip"] = row_clip[best];
	result["clip_name"] = clips[row_clip[best]].name;
	result["time"] = row_frame[best] / clips[row_clip[best]].fps;
	result["cost"] = best_cost;
	result["cost_pose"] = best_pose;
	result["cost_traj"] = best_traj;
	result["continuing_cost"] = continuing;
	result["row"] = best;
	return result;
}

PackedFloat32Array PoseSearchDatabase::get_features(int p_clip, double p_time) const {
	PackedFloat32Array out;
	const int r = row_of(p_clip, p_time);
	if (r < 0 || !built) {
		return out;
	}
	out.resize(DIMS);
	for (int i = 0; i < DIMS; i++) {
		out[i] = rows[(size_t)r * DIMS + i];
	}
	return out;
}

Dictionary PoseSearchDatabase::get_stats() const {
	Dictionary d;
	d["clips"] = (int)clips.size();
	d["rows"] = (int)row_clip.size();
	d["dims"] = DIMS;
	Array scales;
	for (const Group &g : groups) {
		scales.push_back(g.scale);
	}
	d["group_scales"] = scales;
	return d;
}

void PoseSearchDatabase::sample_pose_local(int p_clip, double p_time, std::vector<Transform3D> &r_local) const {
	const Clip &c = clips[p_clip];
	std::vector<BoneTrack> tracks;
	track_indices(c.animation, tracks);
	const double length = c.animation->get_length();
	double t = c.loop ? Math::fposmod(p_time, length) : std::clamp(p_time, 0.0, length);
	sample_local(c.animation, tracks, t, r_local);
	// the clip's own travel and turn are the game's business (the matcher returns them): the hips are put in the character's frame
	const Vector2 root = root_at(p_clip, p_time);
	const double yaw = yaw_at(p_clip, p_time);
	Transform3D &h = r_local[hips];
	if (bone_parent[hips] < 0) {
		const Vector2 shifted = turn_to_character(Vector2(h.origin.x - root.x, h.origin.z - root.y), yaw);
		h.origin = Vector3(shifted.x, h.origin.y, shifted.y);
		h.basis = Basis(Vector3(0, 1, 0), -yaw) * h.basis;
	}
}

void PoseSearchDatabase::_bind_methods() {
	ClassDB::bind_method(D_METHOD("setup", "skeleton", "roles"), &PoseSearchDatabase::setup);
	ClassDB::bind_method(D_METHOD("add_clip", "name", "animation", "loop", "tags", "cost_bias"), &PoseSearchDatabase::add_clip, DEFVAL(PackedStringArray()), DEFVAL(0.0));
	ClassDB::bind_method(D_METHOD("build"), &PoseSearchDatabase::build);
	ClassDB::bind_method(D_METHOD("set_group_weight", "group", "weight"), &PoseSearchDatabase::set_group_weight);
	ClassDB::bind_method(D_METHOD("get_group_weight", "group"), &PoseSearchDatabase::get_group_weight);
	ClassDB::bind_method(D_METHOD("get_clip_count"), &PoseSearchDatabase::get_clip_count);
	ClassDB::bind_method(D_METHOD("get_clip_name", "index"), &PoseSearchDatabase::get_clip_name);
	ClassDB::bind_method(D_METHOD("get_clip_length", "index"), &PoseSearchDatabase::get_clip_length);
	ClassDB::bind_method(D_METHOD("get_clip_loops", "index"), &PoseSearchDatabase::get_clip_loops);
	ClassDB::bind_method(D_METHOD("find_clip", "name"), &PoseSearchDatabase::find_clip);
	ClassDB::bind_method(D_METHOD("get_row_count"), &PoseSearchDatabase::get_row_count);
	ClassDB::bind_method(D_METHOD("predict_trajectory", "velocity", "wanted_velocity", "yaw", "wanted_yaw", "velocity_halflife", "yaw_halflife"), &PoseSearchDatabase::predict_trajectory, DEFVAL(0.25), DEFVAL(0.2));
	ClassDB::bind_method(D_METHOD("search", "clip", "time", "desired", "tags", "exclude_seconds"), &PoseSearchDatabase::search, DEFVAL(PackedStringArray()), DEFVAL(0.25));
	ClassDB::bind_method(D_METHOD("get_features", "clip", "time"), &PoseSearchDatabase::get_features);
	ClassDB::bind_method(D_METHOD("clip_allowed", "clip", "tags"), &PoseSearchDatabase::clip_allowed);
	ClassDB::bind_method(D_METHOD("get_stats"), &PoseSearchDatabase::get_stats);
	ClassDB::bind_method(D_METHOD("root_at", "clip", "time"), &PoseSearchDatabase::root_at);
	ClassDB::bind_method(D_METHOD("yaw_at", "clip", "time"), &PoseSearchDatabase::yaw_at);
}

// ---------------------------------------------------------------- matcher

void MotionMatcher::start(const String &p_clip, double p_time) {
	ERR_FAIL_COND(database.is_null());
	const int c = database->find_clip(p_clip);
	ERR_FAIL_COND_MSG(c < 0, "MotionMatcher.start: no such clip " + p_clip);
	clip = c;
	time = p_time;
	prev_clip = -1;
	blend = 0.0;
	since_search = 0.0;
	switches = 0;
	last_clip_name = p_clip;
}

Dictionary MotionMatcher::update(double p_delta, const Dictionary &p_desired) {
	Dictionary out;
	ERR_FAIL_COND_V(database.is_null() || clip < 0, out);
	const PoseSearchDatabase::Clip &c = database->clip(clip);
	const double length = c.animation->get_length();
	const double old_time = time;
	const Vector2 old_root = database->root_at(clip, old_time);
	const double old_yaw = database->yaw_at(clip, old_time);
	time += p_delta;
	bool force = false;
	bool at_end = false;
	const double end = c.loop ? length : (c.frames - 1 - 6) / c.fps; // a clip that does not loop stops being a candidate shortly before its end
	if (!c.loop && time >= end) {
		time = end;
		force = true;
		at_end = true; // the last candidate row is the very frame playing: it must not win again
	}
	if (!database->clip_allowed(clip, tags)) { // the state changed (a crouch, a jump): the frame playing is no longer a candidate
		force = true;
	}
	const Vector2 new_root = database->root_at(clip, time);
	Vector2 root_delta = turn_to_character(new_root - old_root, old_yaw);
	double yaw_delta = database->yaw_at(clip, time) - old_yaw;
	if (c.loop) {
		time = Math::fposmod(time, length);
	}
	if (prev_clip >= 0) {
		prev_time += p_delta;
		blend = std::max(0.0, blend - p_delta / std::max(blend_time, 1e-3));
		if (blend <= 0.0) {
			prev_clip = -1;
		}
	}
	since_search += p_delta;
	last_switched = false;
	if (since_search >= search_interval || force) {
		since_search = 0.0;
		const Dictionary best = database->search(clip, time, p_desired, tags, at_end ? 0.6 : (force ? 0.0 : same_clip_exclusion));
		if (!best.is_empty()) {
			const double best_cost = best["cost"];
			const double playing = double(best["continuing_cost"]) - continue_bias;
			last_cost = playing;
			out["search_best"] = best_cost;
			out["search_playing"] = playing;
			out["search_clip"] = best["clip_name"];
			out["search_time"] = best["time"];
			if (force || best_cost < playing * (1.0 - switch_margin)) {
				prev_clip = clip;
				prev_time = time;
				blend = 1.0;
				clip = best["clip"];
				time = best["time"];
				last_switched = true;
				last_cost = best_cost;
				last_clip_name = database->get_clip_name(clip);
				switches++;
			}
		}
	}
	out["clip"] = last_clip_name;
	out["time"] = time;
	out["switched"] = last_switched;
	out["cost"] = last_cost;
	out["root"] = root_delta;
	out["yaw"] = yaw_delta;
	return out;
}

void MotionMatcher::apply_pose(Skeleton3D *p_skeleton, double p_weight, const PackedInt32Array &p_only_bones) {
	ERR_FAIL_NULL(p_skeleton);
	ERR_FAIL_COND(database.is_null() || clip < 0);
	database->sample_pose_local(clip, time, pose_a);
	const bool mixing = prev_clip >= 0 && blend > 0.0;
	if (mixing) {
		database->sample_pose_local(prev_clip, prev_time, pose_b);
	}
	const int n = (int)pose_a.size();
	const double w = blend * blend * (3.0 - 2.0 * blend); // smoothstep: a jump starts and ends gently
	std::vector<char> allowed(n, p_only_bones.is_empty() ? 1 : 0);
	for (int bone : p_only_bones) {
		if (bone >= 0 && bone < n) {
			allowed[bone] = 1;
		}
	}
	for (int b = 0; b < n; b++) {
		if (!allowed[b]) {
			continue;
		}
		Vector3 origin = pose_a[b].origin;
		Quaternion q = pose_a[b].basis.get_rotation_quaternion();
		if (mixing) {
			origin = origin.lerp(pose_b[b].origin, w);
			q = q.slerp(pose_b[b].basis.get_rotation_quaternion(), w);
		}
		if (p_weight < 1.0) { // a share of it over the pose already in the skeleton (an animation, for a hand-over without a pop)
			origin = p_skeleton->get_bone_pose_position(b).lerp(origin, p_weight);
			q = p_skeleton->get_bone_pose_rotation(b).slerp(q, p_weight);
		}
		p_skeleton->set_bone_pose_position(b, origin);
		p_skeleton->set_bone_pose_rotation(b, q);
	}
}

void MotionMatcher::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_database", "database"), &MotionMatcher::set_database);
	ClassDB::bind_method(D_METHOD("get_database"), &MotionMatcher::get_database);
	ClassDB::bind_method(D_METHOD("set_search_interval", "seconds"), &MotionMatcher::set_search_interval);
	ClassDB::bind_method(D_METHOD("get_search_interval"), &MotionMatcher::get_search_interval);
	ClassDB::bind_method(D_METHOD("set_blend_time", "seconds"), &MotionMatcher::set_blend_time);
	ClassDB::bind_method(D_METHOD("get_blend_time"), &MotionMatcher::get_blend_time);
	ClassDB::bind_method(D_METHOD("set_switch_margin", "fraction"), &MotionMatcher::set_switch_margin);
	ClassDB::bind_method(D_METHOD("get_switch_margin"), &MotionMatcher::get_switch_margin);
	ClassDB::bind_method(D_METHOD("set_continue_bias", "cost"), &MotionMatcher::set_continue_bias);
	ClassDB::bind_method(D_METHOD("get_continue_bias"), &MotionMatcher::get_continue_bias);
	ClassDB::bind_method(D_METHOD("set_same_clip_exclusion", "seconds"), &MotionMatcher::set_same_clip_exclusion);
	ClassDB::bind_method(D_METHOD("get_same_clip_exclusion"), &MotionMatcher::get_same_clip_exclusion);
	ClassDB::bind_method(D_METHOD("set_tags", "tags"), &MotionMatcher::set_tags);
	ClassDB::bind_method(D_METHOD("get_tags"), &MotionMatcher::get_tags);
	ClassDB::bind_method(D_METHOD("get_switch_count"), &MotionMatcher::get_switch_count);
	ClassDB::bind_method(D_METHOD("get_clip_name"), &MotionMatcher::get_clip_name);
	ClassDB::bind_method(D_METHOD("get_time"), &MotionMatcher::get_time);
	ClassDB::bind_method(D_METHOD("get_cost"), &MotionMatcher::get_cost);
	ClassDB::bind_method(D_METHOD("start", "clip", "time"), &MotionMatcher::start, DEFVAL(0.0));
	ClassDB::bind_method(D_METHOD("update", "delta", "desired"), &MotionMatcher::update);
	ClassDB::bind_method(D_METHOD("apply_pose", "skeleton", "weight", "only_bones"), &MotionMatcher::apply_pose, DEFVAL(1.0), DEFVAL(PackedInt32Array()));
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "database", PROPERTY_HINT_RESOURCE_TYPE, "PoseSearchDatabase", PROPERTY_USAGE_NONE), "set_database", "get_database");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "search_interval"), "set_search_interval", "get_search_interval");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "blend_time"), "set_blend_time", "get_blend_time");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "switch_margin"), "set_switch_margin", "get_switch_margin");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "continue_bias"), "set_continue_bias", "get_continue_bias");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "same_clip_exclusion"), "set_same_clip_exclusion", "get_same_clip_exclusion");
}

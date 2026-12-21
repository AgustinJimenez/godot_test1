#include "player_slope_clips_native.h"

#include "player_body_native.h"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>

#include <cmath>
#include <map>
#include <string>
#include <vector>

using namespace godot;

namespace {

const char *const DIR = "res://assets/models/dg_slope/";
constexpr double SOURCE_LEG = 0.864; // thigh + shin of the DG rig (m)
constexpr int ANGLE_LIST[3] = { 15, 30, 45 };

// direction -> [source file, slope (deg) the source walk was authored on (+ uphill), height (m) of its ground under the hips above its origin]. Each is rebuilt for every ANGLES
// entry by tilting the walk clip about the left axis, so the feet meet a ramp of that grade (a 45 deg walk on a 30 deg ramp holds its feet 0.3 m above it).
struct Source {
	const char *direction;
	const char *file;
	double slope_deg;
	double ground_y;
};
const Source SOURCES[2] = { { "uphill", "walk_uphill", 40.0, 0.23 }, { "downhill", "walk_downhill", -18.0, -0.09 } };

// target role -> [source joint of this bone, source joint it points at]
struct Aim {
	const char *role;
	const char *from;
	const char *to;
	const char *rest_child; // the role that bone points at in the target's rest pose
};
const Aim AIMS[16] = {
	{ "Spine", "spine", "spine2", "Spine1" }, { "Spine1", "spine2", "spine4", "Spine2" }, { "Spine2", "spine4", "Neck", "Neck" }, { "Neck", "Neck", "Head", "Head" },
	{ "LeftShoulder", "LeftShoulder", "LeftArm", "LeftArm" }, { "LeftArm", "LeftArm", "LeftForeArm", "LeftForeArm" }, { "LeftForeArm", "LeftForeArm", "LeftHand", "LeftHand" },
	{ "RightShoulder", "RightShoulder", "RightArm", "RightArm" }, { "RightArm", "RightArm", "RightForeArm", "RightForeArm" }, { "RightForeArm", "RightForeArm", "RightHand", "RightHand" },
	{ "LeftUpLeg", "LeftUpLeg", "LeftLeg", "LeftLeg" }, { "LeftLeg", "LeftLeg", "LeftFoot", "LeftFoot" }, { "LeftFoot", "LeftFoot", "LeftToeBase", "LeftToeBase" },
	{ "RightUpLeg", "RightUpLeg", "RightLeg", "RightLeg" }, { "RightLeg", "RightLeg", "RightFoot", "RightFoot" }, { "RightFoot", "RightFoot", "RightToeBase", "RightToeBase" },
};
const char *const KEPT[5] = { "Head", "LeftHand", "RightHand", "LeftToeBase", "RightToeBase" };

struct MaxRate {
	int angle;
	double rate;
};
const MaxRate MAX_RATES[3] = { { 15, 0.85 }, { 30, 0.72 }, { 45, 0.6 } };

std::map<StringName, double> &speeds() {
	static std::map<StringName, double> *s = new std::map<StringName, double>();
	return *s;
}

using Joints = std::map<std::string, std::vector<Vector3>>;

// The joints with the hips' mean z and the ground height taken out, then pitched by tilt_deg about the ground point under them (the left axis).
Joints tilted(const Joints &p_joints, double p_tilt_deg, double p_ground_y) {
	double mean_z = 0.0;
	const std::vector<Vector3> &hips = p_joints.at("Hips");
	for (const Vector3 &p : hips) {
		mean_z += p.z;
	}
	mean_z /= (double)hips.size();
	const double c = std::cos(Math::deg_to_rad(p_tilt_deg));
	const double s = std::sin(Math::deg_to_rad(p_tilt_deg));
	Joints out;
	for (const auto &entry : p_joints) {
		std::vector<Vector3> rotated;
		rotated.reserve(entry.second.size());
		for (const Vector3 &p : entry.second) {
			const double y = (double)p.y - p_ground_y;
			const double z = (double)p.z - mean_z;
			rotated.push_back(Vector3(p.x, (real_t)(y * c + z * s), (real_t)(z * c - y * s)));
		}
		out[entry.first] = rotated;
	}
	return out;
}

const Vector3 &joint(const Joints &p_joints, const char *p_name, int p_frame) {
	return p_joints.at(p_name)[(size_t)p_frame];
}

Vector3 rest_direction(Skeleton3D *p_skeleton, PlayerBody *p_body, const char *p_role, const char *p_child_role) {
	const Vector3 from = p_skeleton->get_bone_global_rest(p_skeleton->find_bone(String(p_body->resolve_bone_name(p_role)))).origin;
	const Vector3 to = p_skeleton->get_bone_global_rest(p_skeleton->find_bone(String(p_body->resolve_bone_name(p_child_role)))).origin;
	return (to - from).normalized();
}

// A bone's global basis in the clip being built: an aimed bone's own, else its parent's with its rest.
Basis global_basis(Skeleton3D *p_skeleton, PlayerBody *p_body, int p_bone, const std::map<std::string, Basis> &p_built) {
	if (p_bone < 0) {
		return Basis();
	}
	for (const auto &entry : p_built) {
		if (p_skeleton->find_bone(String(p_body->resolve_bone_name(entry.first.c_str()))) == p_bone) {
			return entry.second;
		}
	}
	return global_basis(p_skeleton, p_body, p_skeleton->get_bone_parent(p_bone), p_built) * p_skeleton->get_bone_rest(p_bone).basis;
}

// How fast the body goes: each foot's travel along z relative to the hips, covered four times per clip (two strides, two steps each).
double ground_speed(const Joints &p_joints, int p_frames, double p_length) {
	double total = 0.0;
	for (const char *side : { "LeftFoot", "RightFoot" }) {
		double low = INFINITY;
		double high = -INFINITY;
		for (int f = 0; f < p_frames; f++) {
			const double z = (double)joint(p_joints, side, f).z - (double)joint(p_joints, "Hips", f).z;
			low = low < z ? low : z;
			high = high > z ? high : z;
		}
		total += (high - low) * 4.0 / p_length; // the DG clips hold two strides: each foot covers its excursion twice
	}
	return total / 2.0;
}

Ref<Animation> build(const Dictionary &p_data, PlayerBody *p_body, const StringName &p_gameplay_name, double p_tilt_deg, double p_ground_y) {
	Skeleton3D *skeleton = p_body->skeleton;
	const int frames = (int)p_data["frames"];
	const double fps = (double)p_data["fps"];
	Joints source;
	const Dictionary raw = p_data["joints"];
	const Array raw_names = raw.keys();
	for (int i = 0; i < raw_names.size(); i++) {
		const Array points = raw[raw_names[i]];
		std::vector<Vector3> list;
		list.reserve((size_t)points.size());
		for (int j = 0; j < points.size(); j++) {
			const Array p = points[j];
			list.push_back(Vector3((real_t)(double)p[0], (real_t)(double)p[1], (real_t)(double)p[2]));
		}
		source[String(raw_names[i]).utf8().get_data()] = list;
	}
	const Joints joints = tilted(source, p_tilt_deg, p_ground_y);
	const auto bone = [&](const char *role) { return skeleton->find_bone(String(p_body->resolve_bone_name(role))); };
	const int hips = bone("Hips");
	const int left_leg = bone("LeftUpLeg");
	const int right_leg = bone("RightUpLeg");
	const int left_foot = bone("LeftFoot");
	if (hips < 0 || left_leg < 0 || right_leg < 0 || left_foot < 0) {
		return Ref<Animation>();
	}
	// the target's own frame: x = its left, y = up, z = forward (a right-handed basis, like the source's)
	Vector3 across = skeleton->get_bone_global_rest(left_leg).origin - skeleton->get_bone_global_rest(right_leg).origin;
	across.y = 0.0f;
	const Vector3 left_t = across.normalized();
	const Basis frame_t = Basis(left_t, Vector3(0, 1, 0), left_t.cross(Vector3(0, 1, 0)));
	const double leg_t = (double)(skeleton->get_bone_global_rest(left_leg).origin - skeleton->get_bone_global_rest(left_foot).origin).length();
	const double scale = leg_t / SOURCE_LEG;

	std::map<std::string, Basis> rest_global;
	for (const Aim &aim : AIMS) {
		rest_global[aim.role] = skeleton->get_bone_global_rest(bone(aim.role)).basis;
	}
	const Transform3D hips_rest = skeleton->get_bone_global_rest(hips);
	const int parent = skeleton->get_bone_parent(hips);
	const Transform3D parent_global = parent >= 0 ? skeleton->get_bone_global_rest(parent) : Transform3D();

	Ref<Animation> clip;
	clip.instantiate();
	clip->set_length((real_t)((double)(frames - 1) / fps));
	clip->set_loop_mode(Animation::LOOP_LINEAR);
	std::map<std::string, int> tracks;
	std::vector<std::string> names;
	for (const Aim &aim : AIMS) {
		names.push_back(aim.role);
	}
	for (const char *role : KEPT) {
		names.push_back(role);
	}
	names.push_back("Hips");
	for (const std::string &role : names) {
		const int track = clip->add_track(Animation::TYPE_ROTATION_3D);
		clip->track_set_path(track, NodePath(String(skeleton->get_name()) + ":" + String(p_body->resolve_bone_name(role.c_str()))));
		tracks[role] = track;
	}
	const int position_track = clip->add_track(Animation::TYPE_POSITION_3D);
	clip->track_set_path(position_track, NodePath(String(skeleton->get_name()) + ":" + String(p_body->resolve_bone_name("Hips"))));

	double mean_x = 0.0;
	for (int f = 0; f < frames; f++) {
		mean_x += (double)joint(joints, "Hips", f).x;
	}
	mean_x /= frames;
	const Vector3 rest_hips_world = hips_rest.origin;
	for (int f = 0; f < frames; f++) {
		const double time = (double)f / fps;
		// pelvis: the source frame (left across the hips, up toward the chest) swung into the target's
		const Vector3 lateral = (joint(joints, "LeftUpLeg", f) - joint(joints, "RightUpLeg", f)).normalized();
		const Vector3 up_s = (joint(joints, "spine4", f) - joint(joints, "Hips", f)).normalized();
		const Vector3 forward_s = lateral.cross(up_s).normalized();
		const Basis pelvis_s = Basis(lateral, forward_s.cross(lateral).normalized(), forward_s);
		std::map<std::string, Basis> global;
		const Basis hips_global = frame_t * pelvis_s * frame_t.inverse() * hips_rest.basis;
		global["Hips"] = hips_global;
		const Vector3 hips_origin = joint(joints, "Hips", f);
		const Vector3 world = Vector3(rest_hips_world.x, (real_t)((double)hips_origin.y * scale), rest_hips_world.z) +
				frame_t.xform(Vector3((real_t)((double)hips_origin.x - mean_x), 0.0f, hips_origin.z)) * (real_t)scale;
		clip->position_track_insert_key(position_track, time, parent_global.affine_inverse().xform(world));
		clip->rotation_track_insert_key(tracks["Hips"], time, (parent_global.basis.inverse() * hips_global).get_rotation_quaternion());
		for (const Aim &aim : AIMS) {
			const Vector3 direction_s = (joint(joints, aim.to, f) - joint(joints, aim.from, f)).normalized();
			const Vector3 rest_dir = rest_direction(skeleton, p_body, aim.role, aim.rest_child);
			const Quaternion swing(rest_dir, frame_t.xform(direction_s));
			const Basis role_global = Basis(swing) * rest_global[aim.role];
			global[aim.role] = role_global;
			const int bone_index = bone(aim.role);
			const Basis parent_basis = global_basis(skeleton, p_body, skeleton->get_bone_parent(bone_index), global);
			clip->rotation_track_insert_key(tracks[aim.role], time, (parent_basis.inverse() * role_global).get_rotation_quaternion());
		}
		for (const char *role : KEPT) {
			clip->rotation_track_insert_key(tracks[role], time, skeleton->get_bone_rest(bone(role)).basis.get_rotation_quaternion());
		}
	}
	speeds()[p_gameplay_name] = ground_speed(joints, frames, clip->get_length()) * scale;
	return clip;
}

} // namespace

void PlayerSlopeClips::_bind_methods() {
	ClassDB::bind_static_method("PlayerSlopeClips", D_METHOD("angles"), &PlayerSlopeClips::angles);
	ClassDB::bind_static_method("PlayerSlopeClips", D_METHOD("add_to", "library", "body"), &PlayerSlopeClips::add_to);
	ClassDB::bind_static_method("PlayerSlopeClips", D_METHOD("clip_name", "direction", "angle"), &PlayerSlopeClips::clip_name);
	ClassDB::bind_static_method("PlayerSlopeClips", D_METHOD("is_slope_clip", "name"), &PlayerSlopeClips::is_slope_clip);
	ClassDB::bind_static_method("PlayerSlopeClips", D_METHOD("clip_for", "slope_deg", "current"), &PlayerSlopeClips::clip_for);
	ClassDB::bind_static_method("PlayerSlopeClips", D_METHOD("max_rate", "target"), &PlayerSlopeClips::max_rate);
	ClassDB::bind_static_method("PlayerSlopeClips", D_METHOD("ref_speed", "target"), &PlayerSlopeClips::ref_speed);
}

Array PlayerSlopeClips::angles() {
	Array out;
	for (const int angle : ANGLE_LIST) {
		out.push_back(angle);
	}
	return out;
}

void PlayerSlopeClips::add_to(const Ref<AnimationLibrary> &p_library, Object *p_body_object) {
	PlayerBody *body = Object::cast_to<PlayerBody>(p_body_object);
	if (body == nullptr || body->skeleton == nullptr || body->skeleton->find_bone("Hips") >= 0 || !p_library->has_animation("unarmed_walk")) {
		return;
	}
	for (const Source &source : SOURCES) {
		const Ref<FileAccess> file = FileAccess::open(String(DIR) + String(source.file) + ".json", FileAccess::READ);
		if (file.is_null()) {
			continue;
		}
		const Variant parsed = JSON::parse_string(file->get_as_text());
		if (parsed.get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary data = parsed;
		const bool uphill = String(source.direction) == "uphill";
		for (const int angle : ANGLE_LIST) {
			const double target_deg = (double)angle * (uphill ? 1.0 : -1.0);
			const StringName gameplay_name = clip_name(source.direction, angle);
			const Ref<Animation> clip = build(data, body, gameplay_name, target_deg - source.slope_deg, source.ground_y);
			if (clip.is_valid()) {
				p_library->add_animation(gameplay_name, clip);
			}
		}
	}
}

StringName PlayerSlopeClips::clip_name(const StringName &p_direction, int p_angle) {
	return StringName(String("unarmed_walk_") + String(p_direction) + String("_") + String::num_int64(p_angle));
}

bool PlayerSlopeClips::is_slope_clip(const StringName &p_name) {
	const String text = String(p_name);
	return text.begins_with("unarmed_walk_uphill_") || text.begins_with("unarmed_walk_downhill_");
}

StringName PlayerSlopeClips::clip_for(double p_slope_deg, const StringName &p_current) {
	const StringName direction = p_slope_deg > 0.0 ? StringName("uphill") : StringName("downhill");
	int best = 0;
	double best_gap = INFINITY;
	for (const int angle : ANGLE_LIST) {
		const double gap = std::abs(std::abs(p_slope_deg) - (double)angle);
		if (p_current == clip_name(direction, angle) && gap <= 4.0) {
			return p_current;
		}
		if (gap < best_gap) {
			best_gap = gap;
			best = angle;
		}
	}
	return clip_name(direction, best);
}

double PlayerSlopeClips::max_rate(const StringName &p_target) {
	const String text = String(p_target);
	const int angle = text.get_slice("_", text.get_slice_count("_") - 1).to_int();
	for (const MaxRate &entry : MAX_RATES) {
		if (entry.angle == angle) {
			return entry.rate;
		}
	}
	return 0.85;
}

double PlayerSlopeClips::ref_speed(const StringName &p_target) {
	const auto found = speeds().find(p_target);
	const double speed = found != speeds().end() ? found->second : 1.0;
	return speed > 0.1 ? speed : 0.1;
}

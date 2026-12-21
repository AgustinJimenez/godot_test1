#include "gvhmr_pack_native.h"

#include "gvhmr_clip_ops_native.h"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {
const char *const PACK_DIR = "res://assets/animation/gvhmr_pack/";
const char *const DB_MANIFEST = "E:/repo/gvhmr_work/converted/Kimodo athletic/_db/pose_search_db.json";

Vector3 vec(const Array &p_values) {
	return Vector3((real_t)(double)p_values[0], (real_t)(double)p_values[1], (real_t)(double)p_values[2]);
}

// degrees per joint: [first, middle, last] of the four fingers, and of the thumb
struct Preset {
	const char *name;
	double fingers[3];
	double thumb[3];
};
const Preset PRESETS[] = {
	{ "idle", { 6.0, 12.0, 8.0 }, { 3.0, 5.0, 3.0 } },
	{ "relaxed", { 18.0, 28.0, 20.0 }, { 8.0, 12.0, 8.0 } },
	{ "relaxed_thumb", { 18.0, 28.0, 20.0 }, { 30.0, 35.0, 22.0 } }, // ("relaxed" with the thumb curled in, so a straight thumb does not stick out of a walking hand)
	{ "jog", { 45.0, 60.0, 45.0 }, { 15.0, 22.0, 15.0 } }, // a runner's loosely closed hand
	{ "fist", { 75.0, 95.0, 65.0 }, { 25.0, 35.0, 25.0 } },
};
const char *const FINGERS[4] = { "Index", "Middle", "Ring", "Pinky" };

// action -> [tag the clips carry, body speed the game adds while it plays (m/s along the facing; in-place clips need it), the state after it]
struct ActionSpec {
	const char *name;
	const char *tag;
	double speed;
	const char *after;
};
const ActionSpec ACTIONS[] = {
	{ "jump", "jump", 0.0, "ground" },
	{ "runjump", "runjump", 0.0, "ground" },
	{ "vault", "vault", 3.5, "ground" },
	{ "roll", "roll", 3.0, "ground" },
	{ "slide", "slide", 5.0, "ground" },
	{ "land", "land", 0.0, "ground" },
	{ "grab", "hang_enter", 0.0, "hang" },
	{ "pullup", "pullup", 0.0, "ground" },
	{ "letgo", "hang_exit", 0.0, "ground" },
	{ "ladder_up", "ladder_up", 0.0, "ground" },
	{ "ladder_down", "ladder_down", 0.0, "ground" },
};
const ActionSpec *find_action(const String &p_name) {
	for (const ActionSpec &spec : ACTIONS) {
		if (p_name == spec.name) {
			return &spec;
		}
	}
	return nullptr;
}
double gait_speed(const String &p_gait) {
	if (p_gait == "walk") {
		return 1.3;
	}
	if (p_gait == "run") {
		return 4.0;
	}
	if (p_gait == "sprint") {
		return 6.0;
	}
	return 2.5; // jog and anything unknown
}
const double CROUCH_SPEED = 1.0;
const double SHIMMY_SPEED = 0.35;
} // namespace

// ---------------------------------------------------------------------------------------------------------
// RetargetSmplx

void RetargetSmplx::_bind_methods() {
	ClassDB::bind_static_method("RetargetSmplx", D_METHOD("role_map"), &RetargetSmplx::role_map);
}

Dictionary RetargetSmplx::role_map() {
	const char *pairs[][2] = {
		{ "pelvis", "Hips" }, { "spine1", "Spine" }, { "spine2", "Spine1" }, { "spine3", "Spine2" },
		{ "neck", "Neck" }, { "head", "Head" },
		{ "left_collar", "LeftShoulder" }, { "left_shoulder", "LeftArm" }, { "left_elbow", "LeftForeArm" },
		{ "left_wrist", "LeftHand" }, { "right_collar", "RightShoulder" }, { "right_shoulder", "RightArm" },
		{ "right_elbow", "RightForeArm" }, { "right_wrist", "RightHand" },
		{ "left_hip", "LeftUpLeg" }, { "left_knee", "LeftLeg" }, { "left_ankle", "LeftFoot" }, { "left_foot", "LeftToeBase" },
		{ "right_hip", "RightUpLeg" }, { "right_knee", "RightLeg" }, { "right_ankle", "RightFoot" }, { "right_foot", "RightToeBase" },
	};
	Dictionary map;
	for (const auto &pair : pairs) {
		map[StringName(pair[0])] = StringName(pair[1]);
	}
	return map;
}

// ---------------------------------------------------------------------------------------------------------
// SmplxJsonSource

void SmplxJsonSource::_bind_methods() {
	ClassDB::bind_static_method("SmplxJsonSource", D_METHOD("load_clip", "path"), &SmplxJsonSource::load_clip);
}

// Builds a Skeleton3D and an Animation from a tools/gvhmr/smplx_motion_to_json.py file: no Blender, no FBX.
// The bones have identity rest rotations (SMPL-X's local rotations are relative to that); the pelvis position track is the translation plus the pelvis rest joint.
Dictionary SmplxJsonSource::load_clip(const String &p_path) {
	const Dictionary data = JSON::parse_string(FileAccess::get_file_as_string(p_path));
	const Array names = data["names"];
	const Array parents = data["parents"];
	const Array rest = data["rest"];
	// SMPL-X's origin is not on the floor: lift everything so the rest pose's feet stand on y = 0
	const double ground = std::fmin((double)vec(rest[names.find("left_foot")]).y, (double)vec(rest[names.find("right_foot")]).y);
	const Vector3 lift(0.0f, (real_t)-ground, 0.0f);
	Skeleton3D *skeleton = memnew(Skeleton3D);
	skeleton->set_name("Skeleton3D");
	for (int index = 0; index < names.size(); index++) {
		skeleton->add_bone(String(names[index]));
	}
	for (int index = 0; index < names.size(); index++) {
		const int parent = (int)parents[index];
		skeleton->set_bone_parent(index, parent);
		const Vector3 here = vec(rest[index]);
		const Vector3 origin = parent < 0 ? here + lift : here - vec(rest[parent]);
		skeleton->set_bone_rest(index, Transform3D(Basis(), origin));
	}
	skeleton->reset_bone_poses();
	const double fps = data["fps"];
	const int frames = (int)data["frames"];
	Ref<Animation> animation;
	animation.instantiate();
	animation->set_length((real_t)((double)(frames - 1) / fps));
	const Array rotations = data["rotations"];
	const Array transl = data["transl"];
	const Vector3 pelvis_rest = vec(rest[0]); // (the translation already puts the feet on the floor: the lift is only for the rest pose)
	const int position_track = animation->add_track(Animation::TYPE_POSITION_3D);
	animation->track_set_path(position_track, NodePath(String("Skeleton3D:") + String(names[0])));
	std::vector<int> rotation_tracks;
	for (int bone = 0; bone < 22; bone++) {
		const int track = animation->add_track(Animation::TYPE_ROTATION_3D);
		animation->track_set_path(track, NodePath(String("Skeleton3D:") + String(names[bone])));
		rotation_tracks.push_back(track);
	}
	for (int frame = 0; frame < frames; frame++) {
		const double time = (double)frame / fps;
		animation->position_track_insert_key(position_track, time, vec(transl[frame]) + pelvis_rest);
		const Array row = rotations[frame];
		for (int bone = 0; bone < 22; bone++) {
			const Vector3 axis_angle((real_t)(double)row[bone * 3], (real_t)(double)row[bone * 3 + 1], (real_t)(double)row[bone * 3 + 2]);
			const real_t angle = axis_angle.length();
			const Quaternion quaternion = angle < 0.000001f ? Quaternion() : Quaternion(axis_angle / angle, angle);
			animation->rotation_track_insert_key(rotation_tracks[bone], time, quaternion);
		}
	}
	Dictionary result;
	result["skeleton"] = skeleton;
	result["animation"] = animation;
	result["fps"] = fps;
	return result;
}

// ---------------------------------------------------------------------------------------------------------
// HandPresets: GVHMR leaves all finger joints still. This writes a constant hand pose into a retargeted clip's finger tracks.

void HandPresets::_bind_methods() {
	ClassDB::bind_static_method("HandPresets", D_METHOD("apply", "animation", "skeleton", "humanoid_map", "preset"), &HandPresets::apply);
}

int HandPresets::apply(const Ref<Animation> &p_animation, Skeleton3D *p_skeleton, const Dictionary &p_humanoid_map, const String &p_preset) {
	const Preset *preset = nullptr;
	for (const Preset &candidate : PRESETS) {
		if (p_preset == candidate.name) {
			preset = &candidate;
		}
	}
	if (preset == nullptr) {
		return 0;
	}
	int written = 0;
	for (const char *side : { "Left", "Right" }) {
		const int hand = p_skeleton->find_bone(String(p_humanoid_map.get(String(side) + String("Hand"), "")));
		if (hand < 0) {
			continue;
		}
		for (int f = 0; f < 5; f++) {
			const bool thumb = f == 4;
			const String finger = thumb ? String("Thumb") : String(FINGERS[f]);
			const double *angles = thumb ? preset->thumb : preset->fingers;
			std::vector<int> chain;
			for (int joint = 1; joint <= 4; joint++) {
				const int bone = p_skeleton->find_bone(String(p_humanoid_map.get(vformat("%sHand%s%d", side, finger, joint), "")));
				if (bone >= 0) {
					chain.push_back(bone);
				}
			}
			if (chain.size() < 2) {
				continue;
			}
			const int tip = chain.back();
			const int count = std::min(3, (int)chain.size() - (chain.size() == 4 ? 1 : 0));
			for (int index = 0; index < count; index++) {
				const int bone = chain[index];
				const Quaternion turn = _curl_turn(p_skeleton, bone, tip, hand, Math::deg_to_rad(angles[index]));
				const Quaternion rest_rotation = p_skeleton->get_bone_rest(bone).basis.get_rotation_quaternion();
				_set_constant(p_animation, p_skeleton, bone, rest_rotation * turn);
				written++;
			}
		}
	}
	return written;
}

// The local-axis rotation of `bone` (of the given angle) that moves `tip` closest to `hand`.
Quaternion HandPresets::_curl_turn(Skeleton3D *p_skeleton, int p_bone, int p_tip, int p_hand, double p_angle) {
	Quaternion best;
	double best_distance = _distance(p_skeleton, p_bone, p_tip, p_hand, Quaternion());
	const Vector3 axes[3] = { Vector3(1, 0, 0), Vector3(0, 1, 0), Vector3(0, 0, 1) };
	for (const Vector3 &axis : axes) {
		for (double sign : { 1.0, -1.0 }) {
			const Quaternion candidate(axis, (real_t)(p_angle * sign));
			const double distance = _distance(p_skeleton, p_bone, p_tip, p_hand, candidate);
			if (distance < best_distance - 0.0005) {
				best_distance = distance;
				best = candidate;
			}
		}
	}
	return best;
}

double HandPresets::_distance(Skeleton3D *p_skeleton, int p_bone, int p_tip, int p_hand, const Quaternion &p_turn) {
	const Quaternion saved = p_skeleton->get_bone_pose_rotation(p_bone);
	p_skeleton->set_bone_pose_rotation(p_bone, p_skeleton->get_bone_rest(p_bone).basis.get_rotation_quaternion() * p_turn);
	const Vector3 tip_position = _global(p_skeleton, p_tip).origin;
	const Vector3 hand_position = _global(p_skeleton, p_hand).origin;
	p_skeleton->set_bone_pose_rotation(p_bone, saved);
	return (double)tip_position.distance_to(hand_position);
}

Transform3D HandPresets::_global(Skeleton3D *p_skeleton, int p_index) {
	Transform3D result = p_skeleton->get_bone_pose(p_index);
	int parent = p_skeleton->get_bone_parent(p_index);
	while (parent >= 0) {
		result = p_skeleton->get_bone_pose(parent) * result;
		parent = p_skeleton->get_bone_parent(parent);
	}
	return result;
}

void HandPresets::_set_constant(const Ref<Animation> &p_animation, Skeleton3D *p_skeleton, int p_bone, const Quaternion &p_rotation) {
	const NodePath path(String(p_skeleton->get_name()) + String(":") + p_skeleton->get_bone_name(p_bone));
	int track = p_animation->find_track(path, Animation::TYPE_ROTATION_3D);
	if (track < 0) {
		track = p_animation->add_track(Animation::TYPE_ROTATION_3D);
		p_animation->track_set_path(track, path);
	} else {
		for (int key = p_animation->track_get_key_count(track) - 1; key >= 0; key--) {
			p_animation->track_remove_key(track, key);
		}
	}
	p_animation->rotation_track_insert_key(track, 0.0, p_rotation);
	p_animation->rotation_track_insert_key(track, p_animation->get_length(), p_rotation);
}

// ---------------------------------------------------------------------------------------------------------
// GvhmrPack: the animation pack made from generated video (AGENT_TASKS/089), retargeted at run time onto any humanoid skeleton.

void GvhmrPack::_bind_methods() {
	ClassDB::bind_static_method("GvhmrPack", D_METHOD("dir"), &GvhmrPack::dir);
	ClassDB::bind_static_method("GvhmrPack", D_METHOD("catalog"), &GvhmrPack::catalog);
	ClassDB::bind_static_method("GvhmrPack", D_METHOD("source_path", "entry"), &GvhmrPack::source_path);
	ClassDB::bind_static_method("GvhmrPack", D_METHOD("options_of", "entry"), &GvhmrPack::options_of);
	ClassDB::bind_static_method("GvhmrPack", D_METHOD("add_to", "library", "target_skeleton", "humanoid_map", "ratings"), &GvhmrPack::add_to, DEFVAL(PackedStringArray({ "ok", "usable" })));
	ClassDB::bind_static_method("GvhmrPack", D_METHOD("add_named", "library", "target_skeleton", "humanoid_map", "names"), &GvhmrPack::add_named);
	ClassDB::bind_static_method("GvhmrPack", D_METHOD("retarget", "source_json", "target_skeleton", "humanoid_map", "options"), &GvhmrPack::retarget);
}

String GvhmrPack::dir() {
	return PACK_DIR;
}

// The catalog entries: {name, category, rating (ok|usable|weak|failed), loop, in_place, speed, hands}.
Array GvhmrPack::catalog() {
	const String path = String(PACK_DIR) + String("catalog.json");
	if (!FileAccess::file_exists(path)) {
		return Array();
	}
	return JSON::parse_string(FileAccess::get_file_as_string(path));
}

// The json a catalog entry is made from (a derived entry, a reversed climb, names its source clip).
String GvhmrPack::source_path(const Dictionary &p_entry) {
	return vformat("%sjson/%s.json", PACK_DIR, String(p_entry.get("source", p_entry["name"])));
}

// The retarget options of a catalog entry: every flag it carries (the game and the character editor build them the same way).
Dictionary GvhmrPack::options_of(const Dictionary &p_entry) {
	Dictionary o;
	o["contacts"] = vformat("%sjson/%s_contacts.json", PACK_DIR, String(p_entry["name"]));
	o["speed"] = (double)p_entry.get("speed", 0.0);
	o["inplace"] = (bool)p_entry.get("in_place", false);
	o["hands"] = String(p_entry.get("hands", "relaxed"));
	o["force_loop"] = (bool)p_entry.get("loop", false);
	o["flatten_y"] = (bool)p_entry.get("flatten_y", false);
	o["reverse"] = (bool)p_entry.get("reverse", false);
	o["lock_hips"] = (bool)p_entry.get("lock_hips", false);
	o["lock_xz"] = (bool)p_entry.get("lock_xz", false);
	o["yaw"] = (double)p_entry.get("yaw", 0.0);
	o["damp"] = (double)p_entry.get("damp", 1.0);
	o["knee_alignment"] = (double)p_entry.get("knee_alignment", 0.0);
	return o;
}

// Adds the catalog clips with one of `ratings` to `library` as "gvhmr_<Name>", retargeted onto `target_skeleton`. Returns how many were added.
int GvhmrPack::add_to(const Ref<AnimationLibrary> &p_library, Skeleton3D *p_target_skeleton, const Dictionary &p_humanoid_map, const PackedStringArray &p_ratings) {
	int added = 0;
	const Array entries = catalog();
	for (int i = 0; i < entries.size(); i++) {
		const Dictionary entry = entries[i];
		if (!p_ratings.has(String(entry.get("rating", "")))) {
			continue;
		}
		Ref<Animation> clip = retarget(source_path(entry), p_target_skeleton, p_humanoid_map, options_of(entry));
		p_library->add_animation(StringName("gvhmr_" + String(entry["name"])), clip);
		added++;
	}
	return added;
}

// Adds only the catalog clips called `names` (any rating) as "gvhmr_<Name>": what a feature needs of a big pack without the load time of the rest.
int GvhmrPack::add_named(const Ref<AnimationLibrary> &p_library, Skeleton3D *p_target_skeleton, const Dictionary &p_humanoid_map, const Array &p_names) {
	int added = 0;
	const Array entries = catalog();
	for (int i = 0; i < entries.size(); i++) {
		const Dictionary entry = entries[i];
		const String name = entry["name"];
		if (!p_names.has(name) || p_library->has_animation(StringName("gvhmr_" + name))) {
			continue;
		}
		Ref<Animation> clip = retarget(source_path(entry), p_target_skeleton, p_humanoid_map, options_of(entry));
		p_library->add_animation(StringName("gvhmr_" + name), clip);
		added++;
	}
	return added;
}

// One clip (a smplx_motion_to_json.py file) retargeted onto `target_skeleton`. options: speed (m/s, 0 keeps GVHMR's), inplace, hands ("relaxed" | "fist" | ""),
// contacts (foot_report.py's json path), force_loop. The clip edits below are native (GvhmrClipOpsNative: loops over every key of a clip).
Ref<Animation> GvhmrPack::retarget(const String &p_source_json, Skeleton3D *p_target_skeleton, const Dictionary &p_humanoid_map, const Dictionary &p_options) {
	const Dictionary clip = SmplxJsonSource::load_clip(p_source_json);
	Skeleton3D *source_skeleton = Object::cast_to<Skeleton3D>((Object *)clip["skeleton"]);
	Ref<Animation> animation = clip["animation"];
	const Dictionary &map = p_humanoid_map;
	Ref<HumanoidBoneMapConfig> config = HumanoidRetargeter::build_bone_map_config(RetargetSmplx::role_map(), map);
	// Keep the rest-relative pelvis, spine and neck rotations. SMPL-X has a different spine curve and shoulder slope. Copying those joint offsets as
	// absolute directions bends even a neutral avatar into the source's shape. Only limbs need world-space aiming to bridge the different arm rest poses.
	Array chains;
	const char *sides[2][2] = { { "left", "Left" }, { "right", "Right" } };
	for (const auto &side : sides) {
		const String lo = side[0];
		const String hi = side[1];
		Array c1;
		c1.push_back(lo + String("_hip"));
		c1.push_back(lo + String("_knee"));
		c1.push_back(map[hi + String("UpLeg")]);
		c1.push_back(map[hi + String("Leg")]);
		chains.push_back(c1);
		Array c2;
		c2.push_back(lo + String("_knee"));
		c2.push_back(lo + String("_ankle"));
		c2.push_back(map[hi + String("Leg")]);
		c2.push_back(map[hi + String("Foot")]);
		chains.push_back(c2);
		Array c3;
		c3.push_back("limit_swing");
		c3.push_back(map[hi + String("Shoulder")]);
		c3.push_back(map[hi + String("Arm")]);
		c3.push_back((double)p_options.get("collar_limit", 25.0));
		chains.push_back(c3);
		Array c4;
		c4.push_back(lo + String("_shoulder"));
		c4.push_back(lo + String("_elbow"));
		c4.push_back(map[hi + String("Arm")]);
		c4.push_back(map[hi + String("ForeArm")]);
		chains.push_back(c4);
		Array c5;
		c5.push_back(lo + String("_elbow"));
		c5.push_back(lo + String("_wrist"));
		c5.push_back(map[hi + String("ForeArm")]);
		c5.push_back(map[hi + String("Hand")]);
		chains.push_back(c5);
	}
	Dictionary foot_lock;
	const String contacts_path = p_options.get("contacts", "");
	if (!contacts_path.is_empty() && FileAccess::file_exists(contacts_path)) {
		const Dictionary contacts = JSON::parse_string(FileAccess::get_file_as_string(contacts_path));
		foot_lock["planted"] = contacts["planted"];
		foot_lock["fps"] = contacts["fps"];
		foot_lock["blend"] = 3;
		Array legs;
		Array left_leg;
		left_leg.push_back(map["LeftUpLeg"]);
		left_leg.push_back(map["LeftLeg"]);
		left_leg.push_back(map["LeftFoot"]);
		Array right_leg;
		right_leg.push_back(map["RightUpLeg"]);
		right_leg.push_back(map["RightLeg"]);
		right_leg.push_back(map["RightFoot"]);
		legs.push_back(left_leg);
		legs.push_back(right_leg);
		foot_lock["legs"] = legs;
	}
	Array hips_args;
	hips_args.push_back("left_hip");
	hips_args.push_back("right_hip");
	hips_args.push_back(map["LeftUpLeg"]);
	hips_args.push_back(map["RightUpLeg"]);
	const bool force_loop = p_options.get("force_loop", false);
	const bool inplace = p_options.get("inplace", false);
	const double wanted_speed = p_options.get("speed", 0.0);
	if (wanted_speed > 0.0 && !inplace) { // GVHMR static-camera travel under-reads: rescale the hips travel to a target m/s (a first retarget only to measure it)
		const double measured = GvhmrClipOpsNative::hips_speed(HumanoidRetargeter::retarget_clip(source_skeleton, animation, p_target_skeleton, config, force_loop, false, chains, hips_args, Dictionary()));
		if (measured >= 0.05) {
			GvhmrClipOpsNative::scale_source_travel(animation, wanted_speed / measured); // (the source track: the foot lock then sees the final motion)
		}
	}
	Ref<Animation> result = HumanoidRetargeter::retarget_clip(source_skeleton, animation, p_target_skeleton, config, force_loop, false, chains, hips_args, foot_lock);
	const double alignment = p_options.get("knee_alignment", 0.0);
	if (alignment > 0.0) {
		GvhmrClipOpsNative::align_walk_knees(result, p_target_skeleton, map, alignment);
	}
	if (inplace) {
		HumanoidRetargeter::make_clip_in_place(result);
	}
	const double damp = p_options.get("damp", 1.0);
	if (damp < 1.0) { // (a clip played over a held pose: its swing is cut to this share of the way from its first pose)
		GvhmrClipOpsNative::damp_rotations(result, damp);
	}
	if ((bool)p_options.get("lock_xz", false)) { // (a clip played while the game moves the body: the pelvis keeps its height and posture but never leaves the capsule)
		const int hips_rest = p_target_skeleton->find_bone(StringName(String(map["Hips"])));
		GvhmrClipOpsNative::lock_hips_horizontal(result, String(map["Hips"]), hips_rest >= 0 ? p_target_skeleton->get_bone_rest(hips_rest).origin : Vector3());
	}
	const double yaw = p_options.get("yaw", 0.0);
	if (std::fabs(yaw) > 0.01) { // (a clip authored with the body turned to one side of the way it travels)
		GvhmrClipOpsNative::yaw_hips(result, String(map["Hips"]), Math::deg_to_rad(yaw));
	}
	if ((bool)p_options.get("lock_hips", false)) { // (the body's own motion is made elsewhere: the clip moves the limbs and the torso, not the pelvis)
		GvhmrClipOpsNative::lock_hips(result, String(map["Hips"]));
	}
	if ((bool)p_options.get("flatten_y", false)) { // (a climb: the body's height is the game's, the clip only moves the limbs)
		GvhmrClipOpsNative::remove_vertical_trend(result, String(map["Hips"]));
	}
	if ((bool)p_options.get("reverse", false)) { // (a climb down is the climb up played backwards)
		GvhmrClipOpsNative::reverse(result);
	}
	const String hands = p_options.get("hands", "");
	if (!hands.is_empty()) {
		HandPresets::apply(result, p_target_skeleton, map, hands);
	}
	memdelete(source_skeleton);
	return result;
}

// ---------------------------------------------------------------------------------------------------------
// MotionMatchingController: locomotion by pose search: the matcher chooses the frame; this class chooses WHICH clips may be chosen (tags) and what the stick asks for.

void MotionMatchingController::_bind_methods() {
	ClassDB::bind_static_method("MotionMatchingController", D_METHOD("db_manifest"), &MotionMatchingController::db_manifest);
	ClassDB::bind_method(D_METHOD("get_database"), &MotionMatchingController::get_database);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "database", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "PoseSearchDatabase"), "", "get_database");
	ClassDB::bind_method(D_METHOD("get_matcher"), &MotionMatchingController::get_matcher);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "matcher", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "MotionMatcher"), "", "get_matcher");
	ClassDB::bind_method(D_METHOD("get_skeleton"), &MotionMatchingController::get_skeleton);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "skeleton", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "Skeleton3D"), "", "get_skeleton");
	ClassDB::bind_method(D_METHOD("get_position"), &MotionMatchingController::get_position);
	ClassDB::bind_method(D_METHOD("set_position", "value"), &MotionMatchingController::set_position);
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "position", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_position", "get_position");
	ClassDB::bind_method(D_METHOD("get_yaw"), &MotionMatchingController::get_yaw);
	ClassDB::bind_method(D_METHOD("set_yaw", "value"), &MotionMatchingController::set_yaw);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "yaw", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_yaw", "get_yaw");
	ClassDB::bind_method(D_METHOD("get_velocity"), &MotionMatchingController::get_velocity);
	ClassDB::bind_method(D_METHOD("set_velocity", "value"), &MotionMatchingController::set_velocity);
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "velocity", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_velocity", "get_velocity");
	ClassDB::bind_method(D_METHOD("get_state"), &MotionMatchingController::get_state);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "state", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_state");
	ClassDB::bind_method(D_METHOD("get_action_name"), &MotionMatchingController::get_action_name);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "action_name", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_action_name");
	ClassDB::bind_method(D_METHOD("get_clip_name"), &MotionMatchingController::get_clip_name);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "clip_name", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_clip_name");
	ClassDB::bind_method(D_METHOD("get_heading_goal"), &MotionMatchingController::get_heading_goal);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "heading_goal", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_heading_goal");
	ClassDB::bind_method(D_METHOD("get_last_switched"), &MotionMatchingController::get_last_switched);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "last_switched", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_last_switched");
	ClassDB::bind_method(D_METHOD("setup", "target_skeleton", "humanoid_map", "manifest_path"), &MotionMatchingController::setup, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("place", "position", "yaw"), &MotionMatchingController::place);
	ClassDB::bind_method(D_METHOD("is_busy"), &MotionMatchingController::is_busy);
	ClassDB::bind_method(D_METHOD("update", "delta", "input"), &MotionMatchingController::update);
	ClassDB::bind_method(D_METHOD("follow", "delta", "world_velocity", "wanted_velocity", "facing_yaw", "crouch", "write_pose"), &MotionMatchingController::follow, DEFVAL(true));
}

String MotionMatchingController::db_manifest() {
	return DB_MANIFEST;
}

Skeleton3D *MotionMatchingController::get_skeleton() const {
	return Object::cast_to<Skeleton3D>(ObjectDB::get_instance(skeleton_id));
}

bool MotionMatchingController::setup(Skeleton3D *p_target_skeleton, const Dictionary &p_humanoid_map, const String &p_manifest_path) {
	const String manifest_path = p_manifest_path.is_empty() ? String(DB_MANIFEST) : p_manifest_path;
	skeleton_id = p_target_skeleton != nullptr ? ObjectID(p_target_skeleton->get_instance_id()) : ObjectID();
	if (!FileAccess::file_exists(manifest_path)) {
		UtilityFunctions::push_error(vformat("MotionMatchingController: no database manifest at %s (tools/climb_anims/make_pose_search_db.py makes it)", manifest_path));
		return false;
	}
	const Array manifest = JSON::parse_string(FileAccess::get_file_as_string(manifest_path));
	database.instantiate();
	if (database->setup(p_target_skeleton, p_humanoid_map) != OK) {
		return false;
	}
	Dictionary catalog_by_name;
	const Array entries = GvhmrPack::catalog();
	for (int i = 0; i < entries.size(); i++) {
		const Dictionary entry = entries[i];
		catalog_by_name[String(entry["name"])] = entry;
	}
	for (int i = 0; i < manifest.size(); i++) {
		const Dictionary entry = manifest[i];
		bool loop = entry.get("loop", false);
		Dictionary options;
		options["inplace"] = false;
		options["hands"] = "relaxed";
		options["force_loop"] = loop;
		options["knee_alignment"] = 0.0;
		if (entry.has("catalog") && catalog_by_name.has(String(entry["catalog"]))) { // a clip of the project's pack: made exactly as the game plays it
			const Dictionary catalog_entry = catalog_by_name[String(entry["catalog"])];
			options = GvhmrPack::options_of(catalog_entry);
			loop = catalog_entry.get("loop", false);
		}
		Ref<Animation> clip = GvhmrPack::retarget(String(entry["file"]), p_target_skeleton, p_humanoid_map, options);
		clip->set_loop_mode(loop ? Animation::LOOP_LINEAR : Animation::LOOP_NONE);
		PackedStringArray tags;
		if (entry.has("tags")) {
			tags = PackedStringArray(Array(entry["tags"]));
		} else {
			tags.push_back("loco");
		}
		database->add_clip(String(entry["name"]), clip, loop, tags, (double)entry.get("bias", 0.0));
	}
	database->build();
	matcher.instantiate();
	matcher->set_database(database);
	matcher->set_tags(PackedStringArray({ "loco" }));
	matcher->start("Idle_Athletic", 0.0);
	return database->get_clip_count() > 0;
}

void MotionMatchingController::place(const Vector2 &p_position, double p_yaw) {
	position = p_position;
	yaw = p_yaw;
	heading_goal = p_yaw;
	velocity = Vector2();
}

// Advances the body by one frame. Returns {clip, switched, state, action}.
Dictionary MotionMatchingController::update(double p_delta, const Dictionary &p_input) {
	if (matcher.is_null()) {
		return Dictionary();
	}
	Vector2 wanted_velocity;
	double wanted_yaw = heading_goal;
	Vector2 drive; // what the game adds to the body (world)
	const Vector2 forward((real_t)std::sin(yaw), (real_t)std::cos(yaw));
	const Vector2 left((real_t)std::cos(yaw), (real_t)-std::sin(yaw));
	if (state == "ground") {
		const Vector2 move = p_input.get("move", Vector2());
		const bool crouch = p_input.get("crouch", false);
		const double speed = (crouch ? CROUCH_SPEED : gait_speed(String(p_input.get("gait", "jog")))) * CLAMP((double)move.length(), 0.0, 1.0);
		if (move.length() > 0.05f) {
			wanted_velocity = move.normalized() * (real_t)speed;
			const double face = p_input.get("face", NAN);
			heading_goal = !std::isnan(face) ? face : std::atan2((double)move.x, (double)move.y);
		}
		wanted_yaw = heading_goal;
		matcher->set_tags(PackedStringArray({ crouch ? "crouch" : "loco" }));
		const String action = p_input.get("action", "");
		if (!action.is_empty() && find_action(action) != nullptr) {
			_start_action(action);
		}
	} else if (state == "action") {
		_action_time_left -= p_delta;
		drive = forward * (real_t)_drive;
		if (_action_time_left <= 0.0) {
			state = _after_action;
			action_name = "";
			if (state == "ground") {
				matcher->set_tags(PackedStringArray({ "loco" }));
			}
		}
	} else if (state == "hang") {
		const double shimmy = p_input.get("shimmy", 0.0);
		const String action = p_input.get("action", "");
		if (action == "pullup" || action == "letgo") {
			_start_action(action);
		} else if (std::fabs(shimmy) > 0.2) {
			matcher->set_tags(PackedStringArray({ shimmy > 0.0 ? "shimmy_right" : "shimmy_left" }));
			drive = left * (real_t)(-(shimmy > 0.0 ? 1.0 : -1.0) * SHIMMY_SPEED);
		} else {
			matcher->set_tags(PackedStringArray({ "hang" }));
		}
	}
	const Dictionary desired = database->predict_trajectory(velocity, wanted_velocity, yaw, wanted_yaw, _vel_halflife, _yaw_halflife);
	const Dictionary result = matcher->update(p_delta, desired);
	if (result.is_empty()) {
		return Dictionary();
	}
	const Vector2 local = result["root"];
	const Vector2 world((real_t)(local.x * std::cos(yaw) + local.y * std::sin(yaw)), (real_t)(-local.x * std::sin(yaw) + local.y * std::cos(yaw)));
	position += world + drive * (real_t)p_delta;
	yaw += (double)result["yaw"];
	velocity = world / (real_t)p_delta + drive;
	matcher->apply_pose(get_skeleton());
	if (_action_pending) {
		const int playing = database->find_clip(String(result["clip"]));
		const ActionSpec *spec = find_action(action_name);
		if (spec != nullptr && database->clip_allowed(playing, PackedStringArray({ spec->tag }))) {
			_action_time_left = std::fmax(database->get_clip_length(playing) - (double)result["time"] - 0.25, 0.4);
			_action_pending = false;
		}
	}
	clip_name = String(result["clip"]);
	last_switched = (bool)result["switched"];
	Dictionary out;
	out["clip"] = clip_name;
	out["switched"] = last_switched;
	out["state"] = state;
	out["action"] = action_name;
	return out;
}

// For a body that moves by physics (the player): the matcher only chooses the pose, the body's own velocity and facing are the truth and the clip's root motion is dropped.
Dictionary MotionMatchingController::follow(double p_delta, const Vector2 &p_world_velocity, const Vector2 &p_wanted_velocity, double p_facing_yaw, bool p_crouch, bool p_write_pose) {
	if (matcher.is_null()) {
		return Dictionary();
	}
	velocity = p_world_velocity;
	yaw = p_facing_yaw;
	heading_goal = p_facing_yaw;
	state = "ground";
	matcher->set_tags(PackedStringArray({ p_crouch ? "crouch" : "loco" }));
	const Dictionary desired = database->predict_trajectory(p_world_velocity, p_wanted_velocity, yaw, yaw, _vel_halflife, _yaw_halflife);
	const Dictionary result = matcher->update(p_delta, desired);
	if (result.is_empty()) {
		return Dictionary();
	}
	if (p_write_pose) {
		matcher->apply_pose(get_skeleton());
	}
	clip_name = String(result["clip"]);
	last_switched = (bool)result["switched"];
	Dictionary out;
	out["clip"] = clip_name;
	out["switched"] = last_switched;
	return out;
}

void MotionMatchingController::_start_action(const String &p_action) {
	const ActionSpec *spec = find_action(p_action);
	if (spec == nullptr) {
		return;
	}
	action_name = p_action;
	state = "action";
	_drive = spec->speed;
	_after_action = spec->after;
	matcher->set_tags(PackedStringArray({ spec->tag }));
	_action_time_left = 99.0;
	_action_pending = true; // (the clip the matcher picks decides how long the action lasts: read after the first update)
}

#include "lab_bvh_native.h"

#include "climb_clips_native.h"

#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

const Basis MIRROR(Vector3(-1, 0, 0), Vector3(0, 1, 0), Vector3(0, 0, 1));
constexpr const char *CALIBRATION = "ledge-facing-idle"; // a standing pose in the clips' own set: their roll is read against it
// Each hand this far from the body: between the player's grip (0.22, the clip's arms cross over the head when pulled in to it) and the clip's own (0.33,
// the wrists then fall short of the hold).
constexpr double HAND_HOME = 0.27;
// The clips hold the arms angled into the wall (elbows 0.15 m past the wrists' depth); the body is baked this far out so the elbows and shoulders are not
// inside it, and the hand IK draws the wrists the rest of the way to the ledge.
constexpr double HANDS_OUT = 0.14;

// target role, source joint, child role ("": follow the parent), source child joint
constexpr const char *CHAINS[][4] = {
	{ "Spine", "spinea", "Spine1", "spineb" },
	{ "Spine1", "spineb", "Spine2", "spinec" },
	{ "Spine2", "spinec", "Neck", "neck" },
	{ "Neck", "neck", "Head", "heada" },
	{ "LeftShoulder", "l_clavicle", "LeftArm", "l_shoulder" },
	{ "LeftArm", "l_shoulder", "LeftForeArm", "l_elbow" },
	{ "LeftForeArm", "l_elbow", "LeftHand", "l_wrist" },
	{ "LeftHand", "l_wrist", "LeftHandMiddle1", "l_middlea" },
	{ "RightShoulder", "r_clavicle", "RightArm", "r_shoulder" },
	{ "RightArm", "r_shoulder", "RightForeArm", "r_elbow" },
	{ "RightForeArm", "r_elbow", "RightHand", "r_wrist" },
	{ "RightHand", "r_wrist", "RightHandMiddle1", "r_middlea" },
	{ "LeftUpLeg", "l_upper_leg", "LeftLeg", "l_knee" },
	{ "LeftLeg", "l_knee", "LeftFoot", "l_ankle" },
	{ "LeftFoot", "l_ankle", "LeftToeBase", "l_ball" },
	{ "LeftToeBase", "l_ball", "", "l_toe" },
	{ "RightUpLeg", "r_upper_leg", "RightLeg", "r_knee" },
	{ "RightLeg", "r_knee", "RightFoot", "r_ankle" },
	{ "RightFoot", "r_ankle", "RightToeBase", "r_ball" },
	{ "RightToeBase", "r_ball", "", "r_toe" },
};

Quaternion channel_rotation(const PackedFloat64Array &p_values, int p_base) {
	const double z = Math::deg_to_rad(p_values[p_base + 3]), x = Math::deg_to_rad(p_values[p_base + 4]), y = Math::deg_to_rad(p_values[p_base + 5]);
	return Quaternion(Basis(Vector3(0, 0, 1), z) * Basis(Vector3(1, 0, 0), x) * Basis(Vector3(0, 1, 0), y));
}

// An orthonormal basis with `up` as Y and `side` (made perpendicular) as X.
Basis frame_of(const Vector3 &p_up, const Vector3 &p_side) {
	const Vector3 y = p_up.normalized();
	const Vector3 x = (p_side - y * p_side.dot(y)).normalized();
	return Basis(x, y, x.cross(y));
}

Basis swing(const Vector3 &p_from, const Vector3 &p_to) {
	const Vector3 axis = p_from.cross(p_to);
	if (axis.length() < 0.00001) {
		return p_from.dot(p_to) > 0.0 ? Basis()
									  : Basis(p_from.cross(Math::abs(p_from.y) < 0.9 ? Vector3(0, 1, 0) : Vector3(1, 0, 0)).normalized(), Math_PI);
	}
	return Basis(axis.normalized(), p_from.angle_to(p_to));
}

bool leg_joint(const String &p_joint) {
	for (const char *part : { "pelvis", "upper_leg", "knee", "ankle", "ball", "toe" }) {
		if (p_joint.contains(part)) {
			return true;
		}
	}
	return false;
}

} // namespace

bool BvhClip::load(const String &p_path) {
	const String text = FileAccess::get_file_as_string(p_path);
	if (text.is_empty()) {
		return false;
	}
	*this = BvhClip();
	title = p_path.get_file().get_basename();
	const PackedStringArray lines = text.split("\n");
	std::vector<int> stack;
	int pending = -1;
	int index = 0;
	while (index < lines.size()) {
		const String line = lines[index++].strip_edges();
		if (line.begins_with("ROOT") || line.begins_with("JOINT")) {
			names.push_back(line.get_slice(" ", 1));
			parents.push_back(stack.empty() ? -1 : stack.back());
			offsets.push_back(Vector3());
			pending = names.size() - 1;
		} else if (line.begins_with("End Site")) {
			pending = -1;
		} else if (line == "{") {
			stack.push_back(pending >= 0 ? pending : -2);
		} else if (line == "}") {
			stack.pop_back();
		} else if (line.begins_with("OFFSET") && pending >= 0) {
			const PackedStringArray part = line.split(" ", false);
			offsets[pending] = Vector3(part[1].to_float(), part[2].to_float(), part[3].to_float());
		} else if (line.begins_with("Frame Time:")) {
			frame_time = line.get_slice(":", 1).strip_edges().to_float();
			break;
		}
	}
	while (index < lines.size()) {
		const String row = lines[index++].strip_edges();
		if (!row.is_empty()) {
			frames.push_back(row.split_floats(" ", false));
		}
	}
	return true;
}

std::vector<Transform3D> BvhClip::pose(double p_time, bool p_loop) const {
	const int count = (int)frames.size();
	double position = p_time / frame_time;
	int first, second;
	double mix;
	if (p_loop && count > 1) {
		position = Math::fposmod(position, (double)count);
		first = (int)position % count;
		second = (first + 1) % count;
		mix = position - Math::floor(position);
	} else {
		position = CLAMP(position, 0.0, (double)(count - 1));
		first = (int)position;
		second = MIN(first + 1, count - 1);
		mix = position - first;
	}
	const PackedFloat64Array &a = frames[first], &b = frames[second];
	std::vector<Transform3D> out(names.size());
	for (int j = 0; j < names.size(); j++) {
		const int base = j * 6;
		const Vector3 move(Math::lerp(a[base], b[base], mix), Math::lerp(a[base + 1], b[base + 1], mix), Math::lerp(a[base + 2], b[base + 2], mix));
		// (the position channels are the whole local translation: they repeat the OFFSET)
		const Transform3D local(Basis(channel_rotation(a, base).slerp(channel_rotation(b, base), mix)), move);
		out[j] = parents[j] < 0 ? local : out[parents[j]] * local;
	}
	for (Transform3D &one : out) { // the clips are mirrored against the skeleton (their left is on its right): flip X
		one = Transform3D(MIRROR * one.basis * MIRROR, MIRROR.xform(one.origin));
	}
	return out;
}

BvhRetarget::BvhRetarget(Skeleton3D *p_skeleton, const Dictionary &p_role_map) :
		skeleton(p_skeleton), role_map(p_role_map) {
	const Array roles = role_map.keys();
	for (int i = 0; i < roles.size(); i++) {
		const int bone = skeleton->find_bone(role_map[roles[i]]);
		if (bone >= 0) {
			bone_of[roles[i]] = bone;
		}
	}
	const auto find = [this](const char *p_role) {
		const auto found = bone_of.find(p_role);
		return found != bone_of.end() ? found->second : -1;
	};
	for (const auto &chain : CHAINS) {
		const int bone = find(chain[0]);
		if (bone >= 0) {
			drives[bone] = { chain[1], find(chain[2]), chain[3] };
		}
	}
}

bool BvhRetarget::has_roles() const {
	return bone_of.count("Hips") && bone_of.count("LeftUpLeg") && bone_of.count("RightUpLeg") && bone_of.count("Spine");
}

Vector3 BvhRetarget::rest(const char *p_role) const {
	return skeleton->get_bone_global_rest(bone_of.at(p_role)).origin;
}

Vector3 BvhRetarget::target_forward() const {
	Vector3 total;
	for (const auto &pair : { std::make_pair("LeftFoot", "LeftToeBase"), std::make_pair("RightFoot", "RightToeBase") }) {
		if (bone_of.count(pair.first) && bone_of.count(pair.second)) {
			const Transform3D world = skeleton->get_global_transform();
			total += world.xform(rest(pair.second)) - world.xform(rest(pair.first));
		}
	}
	total.y = 0.0;
	return total.normalized();
}

double BvhRetarget::fit_scale(const BvhClip &p_clip) const {
	const double source_leg = p_clip.offsets[p_clip.joint("l_knee")].length() + p_clip.offsets[p_clip.joint("l_ankle")].length();
	double target_leg = 0.0;
	if (bone_of.count("LeftUpLeg") && bone_of.count("LeftLeg") && bone_of.count("LeftFoot")) {
		const Vector3 knee = rest("LeftLeg");
		target_leg = rest("LeftUpLeg").distance_to(knee) + knee.distance_to(rest("LeftFoot"));
	}
	return target_leg / MAX(source_leg, 0.0001);
}

Vector3 BvhRetarget::to_skeleton(const Vector3 &p_point, const String &p_joint) const {
	Vector3 moved = yaw.xform(p_point - origin);
	if (tilt != 0.0) {
		const Vector3 right = target_forward().cross(Vector3(0, 1, 0));
		moved = pivot + Basis(right, -tilt).xform(moved - pivot);
	}
	moved *= scale;
	if (wall_top < INFINITY && leg_joint(p_joint) && moved.y < wall_top) {
		const Vector3 forward = target_forward();
		const double depth = moved.dot(forward) + wall_margin; // how far it is past the wall's near side
		if (depth > 0.0) {
			moved -= forward * depth;
		}
	}
	return skeleton->get_global_transform().basis.inverse().xform(moved);
}

Basis BvhRetarget::facing_yaw(const BvhClip &p_clip, double p_time) const {
	const std::vector<Transform3D> source = p_clip.pose(p_time, false);
	const Vector3 side = source[p_clip.joint("r_upper_leg")].origin - source[p_clip.joint("l_upper_leg")].origin;
	Vector3 forward = Vector3(0, 1, 0).cross(side); // (the clip is mirrored in `pose`: its left is where the skeleton's is)
	forward.y = 0.0;
	return Basis(Vector3(0, 1, 0), forward.signed_angle_to(target_forward(), Vector3(0, 1, 0)));
}

Vector3 BvhRetarget::point(const BvhClip &p_clip, const std::vector<Transform3D> &p_source, const String &p_joint) const {
	const int found = p_clip.joint(p_joint);
	return found >= 0 ? to_skeleton(p_source[found].origin, p_joint) : Vector3();
}

void BvhRetarget::apply(const BvhClip &p_clip, double p_time, bool p_loop) {
	const std::vector<Transform3D> source = p_clip.pose(p_time, p_loop);
	const int hips = bone_of.at("Hips");
	const int count = skeleton->get_bone_count();
	std::vector<Basis> globals(count);
	for (int bone = 0; bone < count; bone++) {
		const int parent = skeleton->get_bone_parent(bone);
		const Basis parent_basis = parent >= 0 ? globals[parent] : Basis();
		const Transform3D rest_global = skeleton->get_bone_global_rest(bone);
		Basis global = parent_basis * skeleton->get_bone_rest(bone).basis; // not driven: it just follows its parent
		const auto drive = drives.find(bone);
		if (bone == hips) {
			global = hips_basis(p_clip, source, rest_global.basis);
			const Transform3D parent_rest = parent >= 0 ? skeleton->get_bone_global_rest(parent) : Transform3D();
			skeleton->set_bone_pose_position(bone, parent_rest.affine_inverse().xform(point(p_clip, source, "pelvis")));
		} else if (drive != drives.end()) {
			const Drive &way = drive->second;
			const Vector3 wanted = point(p_clip, source, way.child_joint) - point(p_clip, source, way.joint);
			const Vector3 rest_dir = way.child >= 0 ? skeleton->get_bone_global_rest(way.child).origin - rest_global.origin
													: rest_global.origin - skeleton->get_bone_global_rest(parent).origin;
			if (wanted.length() > 0.0001 && rest_dir.length() > 0.0001) {
				global = carry_twist && calib_target.count(bone) ? twisted(p_clip, source, way, bone, wanted.normalized(), rest_dir.normalized(), rest_global.basis)
																 : swing(rest_dir.normalized(), wanted.normalized()) * rest_global.basis;
			}
		}
		globals[bone] = global;
		skeleton->set_bone_pose_rotation(bone, (parent_basis.inverse() * global).get_rotation_quaternion());
	}
}

void BvhRetarget::calibrate(const BvhClip &p_clip, double p_time) {
	const Basis saved_yaw = yaw;
	const bool saved_twist = carry_twist;
	const double saved_tilt = tilt, saved_wall = wall_top;
	yaw = facing_yaw(p_clip, p_time);
	carry_twist = false;
	tilt = 0.0;
	wall_top = INFINITY;
	apply(p_clip, p_time, false);
	calib_yaw = yaw;
	const std::vector<Transform3D> source = p_clip.pose(p_time, false);
	for (const auto &entry : drives) {
		calib_target[entry.first] = skeleton->get_bone_global_pose(entry.first).basis;
		calib_source[entry.first] = source[p_clip.joint(entry.second.joint)].basis;
	}
	skeleton->reset_bone_poses();
	yaw = saved_yaw;
	carry_twist = saved_twist;
	tilt = saved_tilt;
	wall_top = saved_wall;
}

Basis BvhRetarget::twisted(const BvhClip &p_clip, const std::vector<Transform3D> &p_source, const Drive &p_drive, int p_bone, const Vector3 &p_wanted,
		const Vector3 &p_rest_dir, const Basis &p_rest_basis) const {
	const Basis world = tilt != 0.0 ? Basis(target_forward().cross(Vector3(0, 1, 0)), -tilt) : Basis();
	const Basis skeleton_basis = skeleton->get_global_transform().basis;
	const Basis turn = world * yaw * p_source[p_clip.joint(p_drive.joint)].basis * calib_source.at(p_bone).inverse() * calib_yaw.inverse();
	const Basis turned = skeleton_basis.inverse() * turn * skeleton_basis * calib_target.at(p_bone);
	const Vector3 direction = (turned * p_rest_basis.inverse()).xform(p_rest_dir);
	return swing(direction.normalized(), p_wanted) * turned;
}

Basis BvhRetarget::hips_basis(const BvhClip &p_clip, const std::vector<Transform3D> &p_source, const Basis &p_rest) const {
	const Vector3 up = point(p_clip, p_source, "spinea") - point(p_clip, p_source, "pelvis");
	const Vector3 side = point(p_clip, p_source, "r_upper_leg") - point(p_clip, p_source, "l_upper_leg");
	return frame_of(up, side) * frame_of(rest("Spine") - rest("Hips"), rest("RightUpLeg") - rest("LeftUpLeg")).inverse() * p_rest;
}

Ref<Animation> BvhBake::bake(const String &p_file, BvhRetarget &p_retarget) const {
	BvhClip clip, reference;
	if (!clip.load(GALS_DIR + p_file + ".bvh") || !reference.load(String(GALS_DIR) + CALIBRATION + ".bvh")) {
		return Ref<Animation>();
	}
	Skeleton3D *skeleton = p_retarget.skeleton;
	const double anchor_time = anchor == 0 ? 0.0 : clip.last_time();
	p_retarget.scale = p_retarget.fit_scale(clip);
	p_retarget.yaw = p_retarget.facing_yaw(clip, anchor_time);
	const std::vector<Transform3D> source = clip.pose(anchor_time, false);
	const Vector3 wrists = (source[clip.joint("l_wrist")].origin + source[clip.joint("r_wrist")].origin) * 0.5;
	// the wrists `hands_in` past the capsule toward the wall (PlayerClimb::hand_back() plus how far the capsule hangs out)
	const Vector3 forward = p_retarget.yaw.inverse().xform(p_retarget.target_forward());
	const Vector3 hands_at = wrists - forward * hands_in / p_retarget.scale;
	p_retarget.origin = Vector3(hands_at.x, wrists.y - wrist_height / p_retarget.scale, hands_at.z);
	p_retarget.tilt = 0.0;
	p_retarget.wall_top = wall_height - 0.05; // the hold is at the top of the wall; the body below it keeps off the wall
	p_retarget.pivot = p_retarget.yaw.xform(wrists - p_retarget.origin);
	p_retarget.scale = p_retarget.fit_scale(reference);
	p_retarget.calibrate(reference, 0.0);
	p_retarget.scale = p_retarget.fit_scale(clip);
	p_retarget.carry_twist = true;
	Ref<Animation> anim;
	anim.instantiate();
	anim->set_length(clip.last_time());
	anim->set_loop_mode(looping ? Animation::LOOP_LINEAR : Animation::LOOP_NONE);
	const int bones = skeleton->get_bone_count(); // (track N is bone N's rotation)
	for (int bone = 0; bone < bones; bone++) {
		anim->track_set_path(anim->add_track(Animation::TYPE_ROTATION_3D), NodePath(vformat("%s:%s", track_prefix, skeleton->get_bone_name(bone))));
	}
	const int hips = skeleton->find_bone(p_retarget.role_map["Hips"]);
	const int hips_track = anim->add_track(Animation::TYPE_POSITION_3D);
	anim->track_set_path(hips_track, NodePath(vformat("%s:%s", track_prefix, skeleton->get_bone_name(hips))));
	const int count = (int)clip.frames.size();
	for (int frame = 0; frame < count; frame++) {
		const double time = frame * clip.frame_time;
		const double fraction = (double)frame / MAX(count - 1, 1);
		p_retarget.tilt = Math::lerp(tilt_from, tilt_to, Math::smoothstep(0.0, tilt_span, fraction));
		p_retarget.apply(clip, time, false);
		double settle = 0.0;
		if (settle_to.is_valid()) {
			settle = anchor == 1 ? Math::smoothstep(0.65, 1.0, fraction) : 1.0 - Math::smoothstep(0.0, 0.15, fraction);
		}
		for (int bone = 0; bone < bones; bone++) {
			Quaternion rotation = skeleton->get_bone_pose_rotation(bone);
			if (settle > 0.0) {
				rotation = rotation.slerp(settle_to->rotation_track_interpolate(bone, 0.0), settle);
			}
			anim->rotation_track_insert_key(bone, time, rotation);
		}
		anim->position_track_insert_key(hips_track, time, skeleton->get_bone_pose_position(hips));
	}
	p_retarget.tilt = 0.0;
	p_retarget.carry_twist = false;
	p_retarget.wall_top = INFINITY;
	skeleton->reset_bone_poses();
	return anim;
}

// The hang swings the body out from the wall about the hands: the clips hang plumb under them, and the real wall is where the chest and feet are
// (feet 0.5 m past the wrists).
static const double HANG_TILT = Math::deg_to_rad(5.0);
static const GalsClip GALS_CLIPS[] = { // the hang, the grab, the pull-up
	{ "ledge-hang-idle-base", 0, HANG_TILT, HANG_TILT, 1.0 },
	{ "ledge-land-waist-contact_to_ledge-grab-idle", 1, 0.0, HANG_TILT, 1.0 },
	{ "ledge-grab-idle_to_ledge-facing-idle-full", 0, HANG_TILT, 0.0, 0.3 },
};

double godot::gals_hands_in() {
	return PlayerClimb::hand_back() - HANDS_OUT;
}

const GalsClip *godot::gals_clip(const String &p_file) {
	for (const GalsClip &clip : GALS_CLIPS) {
		if (p_file == clip.file) {
			return &clip;
		}
	}
	return nullptr;
}

bool godot::gals_apply_ledge_clips(Player *p_player, bool p_on) {
	if (p_player == nullptr || p_player->climb.is_null() || !p_player->climb->clips_ok) {
		return false;
	}
	if (p_on && !DirAccess::dir_exists_absolute(GALS_DIR)) {
		UtilityFunctions::push_warning("GALS ledge clips: ", GALS_DIR, " not found");
		return false;
	}
	p_player->climb->release();
	PlayerBody *body = p_player->body;
	const Ref<AnimationLibrary> library = body->anim_player->get_animation_library("moves");
	const Ref<Animation> idle = library->get_animation("unarmed_idle");
	const int hips_track = ClimbClips::hips_track(idle);
	const Vector3 stand_hips = idle->track_get_key_value(hips_track, 0);
	Dictionary overrides;
	if (p_on) {
		const StringName names[] = { ClimbClips::idle(), ClimbClips::grab(), ClimbClips::up() };
		BvhRetarget retarget(p_player->skeleton, body->_target_humanoid_map);
		BvhBake bake;
		bake.track_prefix = String(idle->track_get_path(hips_track)).get_slice(":", 0);
		bake.wrist_height = bake.wall_height = GALS_WRIST;
		bake.hands_in = gals_hands_in();
		for (int i = 0; i < 3; i++) {
			const GalsClip &clip = GALS_CLIPS[i];
			bake.anchor = clip.anchor;
			bake.looping = i == 0;
			bake.tilt_from = clip.tilt_from;
			bake.tilt_to = clip.tilt_to;
			bake.tilt_span = clip.tilt_span;
			const Ref<Animation> anim = bake.bake(clip.file, retarget);
			if (anim.is_null()) {
				UtilityFunctions::push_warning("GALS ledge clips: could not bake ", clip.file);
				return false;
			}
			overrides[names[i]] = anim;
			bake.settle_to = overrides[ClimbClips::idle()]; // (the others ease into or out of the hang's first pose)
		}
	}
	if (!ClimbClips::add_to(library, p_player->skeleton, body->_target_humanoid_map, stand_hips, p_player, overrides)) {
		return false;
	}
	if (p_on) {
		p_player->climb->use_clips(GALS_WRIST, GALS_WRIST, PlayerClimb::hang_back_const(), HAND_HOME);
	} else {
		p_player->climb->use_clips();
	}
	UtilityFunctions::print("CLIMB_LAB clips: ", p_on ? "GALS (BVH)" : "Mixamo");
	return true;
}

void godot::gals_dump_chest(Player *p_player) {
	constexpr int STEPS = 12;
	const Ref<AnimationLibrary> library = p_player->body->anim_player->get_animation_library("moves");
	Skeleton3D *skeleton = p_player->skeleton;
	const TypedArray<StringName> names = library->get_animation_list();
	for (int n = 0; n < names.size(); n++) {
		if (!String(names[n]).contains("climb")) {
			continue;
		}
		const Ref<Animation> anim = library->get_animation(names[n]);
		UtilityFunctions::print("CHEST clip ", names[n], " length ", anim->get_length());
		for (int i = 0; i <= STEPS; i++) {
			const double t = anim->get_length() * i / STEPS;
			skeleton->reset_bone_poses();
			for (int track = 0; track < anim->get_track_count(); track++) {
				const int bone = skeleton->find_bone(String(anim->track_get_path(track)).get_slice(":", 1));
				if (bone < 0) {
					continue;
				}
				if (anim->track_get_type(track) == Animation::TYPE_ROTATION_3D) {
					skeleton->set_bone_pose_rotation(bone, anim->rotation_track_interpolate(track, t));
				} else if (anim->track_get_type(track) == Animation::TYPE_POSITION_3D) {
					skeleton->set_bone_pose_position(bone, anim->position_track_interpolate(track, t));
				}
			}
			String line = vformat("CHEST t=%.2f", t);
			for (const char *role : { "Hips", "Spine", "Spine1", "Spine2", "Neck", "Head" }) {
				const Basis basis = skeleton->get_bone_global_pose(skeleton->find_bone(p_player->body->_target_humanoid_map[role])).basis;
				const Vector3 y = basis.get_column(1), z = basis.get_column(2);
				line += vformat(" | %s y(%.2f %.2f %.2f) z(%.2f %.2f %.2f)", role, y.x, y.y, y.z, z.x, z.y, z.z);
			}
			UtilityFunctions::print(line);
		}
	}
	skeleton->reset_bone_poses();
}

void godot::gals_dump_facing(Player *p_player) {
	const Vector3 target = BvhRetarget(p_player->skeleton, p_player->body->_target_humanoid_map).target_forward();
	for (const char *file : { "ledge-facing-idle", "ledge-hang-idle-base", "ledge-land-waist-contact_to_ledge-grab-idle", "ledge-grab-idle_to_ledge-facing-idle-full" }) {
		BvhClip clip;
		if (!clip.load(String(GALS_DIR) + file + ".bvh")) {
			continue;
		}
		for (const double time : { 0.0, clip.last_time() }) {
			const std::vector<Transform3D> source = clip.pose(time, false);
			String line = vformat("FACING %s t=%.2f", file, time);
			const char *const pairs[][3] = { { "legs", "l_upper_leg", "r_upper_leg" }, { "shoulders", "l_shoulder", "r_shoulder" }, { "wrists", "l_wrist", "r_wrist" }, { "feet", "l_ankle", "r_ankle" } };
			for (const auto &pair : pairs) {
				Vector3 forward = Vector3(0, 1, 0).cross(source[clip.joint(pair[2])].origin - source[clip.joint(pair[1])].origin);
				forward.y = 0.0;
				line += vformat(" %s %.0f", pair[0], Math::rad_to_deg(forward.signed_angle_to(target, Vector3(0, 1, 0))));
			}
			UtilityFunctions::print(line);
		}
	}
}

void godot::gals_dump_rest(Player *p_player) {
	Skeleton3D *skeleton = p_player->skeleton;
	skeleton->reset_bone_poses();
	String line = "REST";
	for (const char *role : { "Hips", "Spine", "Spine1", "Spine2", "Neck", "Head", "LeftUpLeg", "RightUpLeg", "LeftArm", "RightArm", "LeftHand", "RightHand" }) {
		const Transform3D global = skeleton->get_bone_global_pose(skeleton->find_bone(p_player->body->_target_humanoid_map[role]));
		const Vector3 y = global.basis.get_column(1), z = global.basis.get_column(2);
		line += vformat(" | %s p(%+.2f %.2f %+.2f)", role, global.origin.x, global.origin.y, global.origin.z) +
				vformat(" y(%.2f %.2f %.2f) z(%.2f %.2f %.2f)", y.x, y.y, y.z, z.x, z.y, z.z);
	}
	UtilityFunctions::print(line);
}

// Is the clip's left on the left? The sign of (right leg - left leg) x (toe direction) on Y: the skeleton's rest gives +1.
void godot::gals_dump_handedness(Player *p_player) {
	Skeleton3D *skeleton = p_player->skeleton;
	skeleton->reset_bone_poses();
	const auto at = [&](const char *p_role) { return skeleton->get_bone_global_pose(skeleton->find_bone(p_player->body->_target_humanoid_map[p_role])).origin; };
	const Vector3 side = at("RightUpLeg") - at("LeftUpLeg");
	Vector3 toes = at("LeftToeBase") - at("LeftFoot");
	toes.y = 0.0;
	UtilityFunctions::print(vformat("HAND skeleton rest side x toes y = %+.2f (side %s toes %s)", side.cross(toes).y, side, toes));
	for (const char *file : { "ledge-facing-idle", "ledge-hang-idle-base" }) {
		BvhClip clip;
		if (!clip.load(String(GALS_DIR) + file + ".bvh")) {
			continue;
		}
		const std::vector<Transform3D> source = clip.pose(0.0, false);
		const Vector3 s = source[clip.joint("r_upper_leg")].origin - source[clip.joint("l_upper_leg")].origin;
		Vector3 t = source[clip.joint("l_toe")].origin - source[clip.joint("l_ankle")].origin;
		t.y = 0.0;
		UtilityFunctions::print(vformat("HAND %s side x toes y = %+.2f (side %s toes %s)", file, s.cross(t).y, s, t));
	}
}

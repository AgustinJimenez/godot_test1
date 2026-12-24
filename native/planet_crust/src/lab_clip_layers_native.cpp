#include "lab_clip_layers_native.h"

#include "gvhmr_pack_native.h"

#include <godot_cpp/classes/class_db_singleton.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/geometry3d.hpp>
#include <godot_cpp/classes/marker3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
const char *const SIDES[2] = { "Left", "Right" };

Vector3 rest_origin(const Skeleton3D *p_skeleton, int p_bone) {
	return p_skeleton->get_bone_global_rest(p_bone).origin;
}
} // namespace

int godot::clip_bone(const Skeleton3D *p_skeleton, const Dictionary &p_roles, const String &p_role) {
	return p_skeleton->find_bone(p_roles.get(p_role, ""));
}

// ---- the head's sway

void ClipHeadSway::setup(const Dictionary &p_roles) {
	bone = clip_bone(get_skeleton(), p_roles, "Neck");
	if (bone < 0) {
		bone = clip_bone(get_skeleton(), p_roles, "Head");
	}
}

void ClipHeadSway::sample(double p_delta, double p_amplitude) {
	time += p_delta;
	// different periods keep the tilt, the nod and the sideways look out of step
	const double yaw = 0.72 * Math::sin(Math_TAU * time / 6.7) + 0.28 * Math::sin(Math_TAU * time / 10.9);
	const double tilt = 0.38 * Math::sin(Math_TAU * time / 8.3);
	const double nod = 0.24 * Math::sin(Math_TAU * time / 5.3);
	degrees = Vector3(nod, yaw, tilt) * p_amplitude;
}

void ClipHeadSway::_process_modification_with_delta(double) {
	if (bone < 0 || degrees.is_zero_approx()) {
		return;
	}
	Skeleton3D *skeleton = get_skeleton();
	Transform3D pose = skeleton->get_bone_global_pose(bone);
	pose.basis = Basis::from_euler(degrees * (Math_PI / 180.0)) * pose.basis;
	skeleton->set_bone_global_pose(bone, pose);
}

String ClipHeadSway::readout() const {
	if (bone < 0) {
		return "Head sway  Unavailable";
	}
	const String side = Math::abs(degrees.y) < 0.05 ? "Center" : (degrees.y > 0.0 ? "Left" : "Right");
	return vformat(String::utf8("Head sway  %s %.1f°    Tilt %.1f°"), side, Math::abs(degrees.y), Math::abs(degrees.z));
}

// ---- the arms' swing

void ClipArmSwing::setup(const Dictionary &p_roles) {
	const Skeleton3D *skeleton = get_skeleton();
	bool all = true;
	for (int side = 0; side < 2; side++) {
		arms[side] = clip_bone(skeleton, p_roles, String(SIDES[side]) + "Arm");
		forearms[side] = clip_bone(skeleton, p_roles, String(SIDES[side]) + "ForeArm");
		all = all && arms[side] >= 0 && forearms[side] >= 0;
	}
	if (all) {
		axis = (rest_origin(skeleton, arms[1]) - rest_origin(skeleton, arms[0])).normalized();
	}
}

void ClipArmSwing::sample(double p_delta, double p_amplitude) {
	time += p_delta;
	const auto swing = [](double p_time, int p_side) { // a slow drift both arms share, and a smaller movement of each one's own
		return 0.62 * Math::sin(Math_TAU * (p_time - 0.38 * p_side) / 5.7) + 0.38 * Math::sin(Math_TAU * p_time / (3.4 + 0.6 * p_side) + p_side * 2.1);
	};
	for (int side = 0; side < 2; side++) {
		degrees[side] = p_amplitude * swing(time, side);
		elbows[side] = 0.65 * (p_amplitude * swing(time - 0.18, side) - degrees[side]); // (the forearm follows the shoulder a little later)
	}
}

void ClipArmSwing::_process_modification_with_delta(double) {
	if (axis.is_zero_approx() || (Vector2(degrees[0], degrees[1]).is_zero_approx() && Vector2(elbows[0], elbows[1]).is_zero_approx())) {
		return;
	}
	Skeleton3D *skeleton = get_skeleton();
	for (int side = 0; side < 2; side++) {
		Transform3D arm = skeleton->get_bone_global_pose(arms[side]);
		Transform3D forearm = skeleton->get_bone_global_pose(forearms[side]);
		const Basis swing(axis, Math::deg_to_rad(degrees[side]));
		forearm.origin = arm.origin + swing.xform(forearm.origin - arm.origin);
		forearm.basis = Basis(axis, Math::deg_to_rad(elbows[side])) * swing * forearm.basis;
		arm.basis = swing * arm.basis;
		skeleton->set_bone_global_pose(arms[side], arm);
		skeleton->set_bone_global_pose(forearms[side], forearm);
	}
}

String ClipArmSwing::readout() const {
	return axis.is_zero_approx() ? String("Arm swing  Unavailable") : vformat(String::utf8("Arm swing   L %+.1f°    R %+.1f°"), degrees[0], degrees[1]);
}

// ---- the look over the shoulder

void ClipShoulderLook::setup(const Dictionary &p_roles) {
	for (const char *role : { "Spine", "Spine1", "Spine2", "Neck", "Head" }) {
		bones.push_back(clip_bone(get_skeleton(), p_roles, role));
	}
	const Dictionary clip = SmplxJsonSource::load_clip("res://assets/animation/gvhmr_pack/json/HY_Look_Over_Shoulder_v2.json");
	const Ref<Animation> motion = clip["animation"];
	fps = clip["fps"];
	memdelete(Object::cast_to<Skeleton3D>(clip["skeleton"]));
	std::vector<int> tracks; // relative to the pelvis: the source pivots on both feet as it looks
	for (const char *joint : { "spine1", "spine2", "spine3", "neck", "head" }) {
		tracks.push_back(motion->find_track(NodePath(String("Skeleton3D:") + joint), Animation::TYPE_ROTATION_3D));
	}
	PackedVector2Array raw;
	for (int i = 0; i < motion->track_get_key_count(tracks[0]); i++) {
		Quaternion rotation;
		Vector2 pair;
		for (size_t j = 0; j < tracks.size(); j++) {
			rotation = rotation * Quaternion(motion->track_get_key_value(tracks[j], i));
			const Vector3 forward = rotation.xform(Vector3(0, 0, 1));
			if (j == 2) {
				pair.x = Math::atan2(forward.x, forward.z);
			} else if (j == 4) {
				pair.y = Math::atan2(forward.x, forward.z);
			}
		}
		raw.push_back(pair);
	}
	for (int i = 0; i < raw.size(); i++) {
		Vector2 mean;
		for (int offset = -3; offset <= 3; offset++) {
			mean += raw[CLAMP(i + offset, 0, (int)raw.size() - 1)];
		}
		angles.push_back(mean / 7.0 - raw[0]);
	}
}

void ClipShoulderLook::start() {
	stop();
	playing = true;
}

void ClipShoulderLook::stop() {
	playing = false;
	elapsed = 0.0;
	turn = Vector2();
}

void ClipShoulderLook::sample(double p_delta, double p_strength) {
	if (!playing) {
		return;
	}
	elapsed += p_delta;
	const double frame = elapsed * fps;
	const int end = angles.size() - 1;
	if (frame >= end) {
		stop();
		return;
	}
	const int i = (int)Math::floor(frame);
	const double fade = Math::smoothstep(0.0, 0.55, MIN(elapsed, (end - frame) / fps));
	turn = angles[i].lerp(angles[i + 1], frame - i) * fade * p_strength / 100.0;
}

void ClipShoulderLook::_process_modification_with_delta(double) {
	if (!playing || turn.is_zero_approx()) {
		return;
	}
	Skeleton3D *skeleton = get_skeleton();
	const double torso = turn.x;
	const double look = turn.y - torso;
	const double shares[5] = { torso * 0.25, torso * 0.35, torso * 0.4, look * 0.45, look * 0.55 };
	Basis before[5];
	for (int i = 0; i < 5; i++) {
		if (bones[i] >= 0) {
			before[i] = skeleton->get_bone_global_pose(bones[i]).basis;
		}
	}
	double total = 0.0;
	for (int i = 0; i < 5; i++) {
		total += shares[i];
		if (bones[i] >= 0) {
			Transform3D pose = skeleton->get_bone_global_pose(bones[i]);
			pose.basis = Basis(Vector3(0, 1, 0), total) * before[i];
			skeleton->set_bone_global_pose(bones[i], pose);
		}
	}
}

String ClipShoulderLook::readout() const {
	return playing ? vformat(String::utf8("Look   %.1f s    Torso %.0f°    Head %.0f°"), elapsed, Math::rad_to_deg(turn.x), Math::rad_to_deg(turn.y)) : String("Shoulder look   Ready");
}

// ---- the walk's swing and glances

constexpr double GLANCE_SECONDS = 2.4;

bool ClipWalkLayer::covers(const String &p_clip) {
	return p_clip == "HY_Walk_Default_v2" || p_clip == "HY_Walk_Masculine_v2";
}

void ClipWalkLayer::setup(const Dictionary &p_roles, const Dictionary &p_settings) {
	settings = p_settings;
	rng.instantiate();
	const Skeleton3D *skeleton = get_skeleton();
	const char *const roles[BONES] = { "LeftFoot", "RightFoot", "LeftArm", "RightArm", "Spine1", "Neck" };
	for (int i = 0; i < BONES; i++) {
		bones[i] = clip_bone(skeleton, p_roles, roles[i]);
		if (bones[i] < 0) {
			return;
		}
	}
	const Vector3 across = rest_origin(skeleton, bones[LEFT_ARM]) - rest_origin(skeleton, bones[RIGHT_ARM]);
	forward = across.cross(Vector3(0, 1, 0)).normalized();
	left = Vector3(0, 1, 0).cross(forward);
}

void ClipWalkLayer::reset() {
	elapsed = GLANCE_SECONDS;
	next = setting("interval");
	angle = stride = change_in = swing = 0.0;
}

void ClipWalkLayer::glance() {
	if (elapsed < GLANCE_SECONDS) {
		return;
	}
	direction = rng->randi_range(0, 1) ? 1 : -1;
	elapsed = 0.0;
	next = setting("interval") * rng->randf_range(0.8, 1.2);
}

void ClipWalkLayer::sample(double p_delta, const String &p_edited) {
	if (p_edited == "reset") {
		reset();
	} else if (p_edited == "interval") {
		next = setting("interval");
	} else if (p_edited == "turn" && setting("turn") > 0.0) {
		glance();
	}
	if (p_delta > 0.0) {
		change_in -= p_delta;
		if (change_in <= 0.0) {
			target = rng->randf_range(-1.0, 1.0);
			change_in = rng->randf_range(1.2, 2.6);
		}
		swing = Math::lerp(swing, target, 1.0 - Math::exp(-p_delta * 2.5));
		next -= p_delta;
		elapsed += p_delta;
		if (next <= 0.0) {
			glance();
		}
	}
	const double t = elapsed / GLANCE_SECONDS;
	angle = direction * setting("turn") * Math::smoothstep(0.0, 0.36, t) * (1.0 - Math::smoothstep(0.55, 1.0, t));
}

double ClipWalkLayer::arm_angle() const {
	return stride * setting("arm") * (1.0 + swing * setting("spread") * 0.01);
}

void ClipWalkLayer::_process_modification_with_delta(double) {
	if (forward.is_zero_approx()) {
		return;
	}
	Skeleton3D *skeleton = get_skeleton();
	const Vector3 step = skeleton->get_bone_global_pose(bones[LEFT_FOOT]).origin - skeleton->get_bone_global_pose(bones[RIGHT_FOOT]).origin;
	stride = CLAMP(step.dot(forward) / 0.7, -1.0, 1.0);
	Transform3D torso = skeleton->get_bone_global_pose(bones[SPINE]);
	Transform3D neck = skeleton->get_bone_global_pose(bones[NECK]);
	Transform3D arm[2] = { skeleton->get_bone_global_pose(bones[LEFT_ARM]), skeleton->get_bone_global_pose(bones[RIGHT_ARM]) };
	const Basis twist(Vector3(0, 1, 0), Math::deg_to_rad(stride * setting("torso")));
	torso.basis = twist * torso.basis;
	skeleton->set_bone_global_pose(bones[SPINE], torso);
	// The shoulders move with the chest, but the gaze and the arms keep their own directions: the extra twist would pull the hands in.
	neck.origin = torso.origin + twist.xform(neck.origin - torso.origin);
	neck.basis = Basis(Vector3(0, 1, 0), Math::deg_to_rad(angle)) * neck.basis;
	skeleton->set_bone_global_pose(bones[NECK], neck);
	const Basis turned(left, Math::deg_to_rad(arm_angle()));
	for (int side = 0; side < 2; side++) {
		arm[side].origin = torso.origin + twist.xform(arm[side].origin - torso.origin);
		arm[side].basis = (side == 0 ? turned : turned.inverse()) * arm[side].basis;
		skeleton->set_bone_global_pose(bones[side == 0 ? LEFT_ARM : RIGHT_ARM], arm[side]);
	}
}

String ClipWalkLayer::readout() const {
	if (forward.is_zero_approx()) {
		return "Walk variation unavailable on this rig";
	}
	String look = setting("turn") == 0.0 ? String("Glances off") : vformat("Next glance in %.1f s", next);
	if (elapsed < GLANCE_SECONDS && setting("turn") > 0.0) {
		look = vformat(String::utf8("Glance  %s  %.1f°"), direction > 0 ? "Left" : "Right", Math::abs(angle));
	}
	return vformat(String::utf8("Arm swing  L %+.1f°   R %+.1f°\nTorso turn  %+.1f°\n%s"), arm_angle(), -arm_angle(), stride * setting("torso"), look);
}

// ---- the drifts of a looping gait

void ClipGaitDrift::setup(const Dictionary &p_roles) {
	const struct {
		const char *role;
		Vector3 limits;
	} table[] = { // (the chest first, then what hangs from it)
		{ "Spine2", Vector3(1.4, 2.2, 1.3) },
		{ "Neck", Vector3(1.0, 1.6, 0.9) },
		{ "Head", Vector3(1.6, 2.4, 1.4) },
		{ "LeftArm", Vector3(4.0, 2.0, 3.0) },
		{ "RightArm", Vector3(4.0, 2.0, 3.0) },
		{ "LeftForeArm", Vector3(3.0, 1.5, 1.5) },
		{ "RightForeArm", Vector3(3.0, 1.5, 1.5) },
	};
	Ref<RandomNumberGenerator> rng;
	rng.instantiate();
	rng->set_seed(7);
	for (const auto &row : table) {
		Bone one;
		one.bone = clip_bone(get_skeleton(), p_roles, row.role);
		if (one.bone < 0) {
			continue;
		}
		one.limits = row.limits;
		for (int channel = 0; channel < 9; channel++) {
			one.periods[channel] = rng->randf_range(2.1, 9.7);
			one.phases[channel] = rng->randf() * Math_TAU;
		}
		bones.push_back(one);
	}
}

void ClipGaitDrift::_process_modification_with_delta(double p_delta) {
	time += p_delta;
	if (amount <= 0.0) {
		return;
	}
	Skeleton3D *skeleton = get_skeleton();
	for (const Bone &one : bones) {
		Vector3 euler;
		for (int axis = 0; axis < 3; axis++) {
			double sum = 0.0;
			for (int k = axis * 3; k < axis * 3 + 3; k++) {
				sum += Math::sin(Math_TAU * time / one.periods[k] + one.phases[k]);
			}
			euler[axis] = sum / 3.0 * 1.6 * one.limits[axis]; // (the mean of three sines rarely passes 0.6: scaled so the swing is about the listed angle)
		}
		Transform3D pose = skeleton->get_bone_global_pose(one.bone);
		pose.basis = Basis::from_euler(euler * amount * (Math_PI / 180.0)) * pose.basis;
		skeleton->set_bone_global_pose(one.bone, pose);
	}
}

// ---- the breaths of an idle

bool ClipIdlePreview::covers(const String &p_clip) {
	return p_clip == "HY_Idle_Default_v2" || p_clip == "HY_Idle_Default_v2_2";
}

void ClipIdlePreview::prepare(const Ref<AnimationLibrary> &p_library, const String &p_clip, Skeleton3D *p_skeleton, const Dictionary &p_roles) {
	base = p_clip;
	duration = setting("normal");
	variation.instantiate();
	variation->configure(settings);
	variation->start();
	bake(p_library, p_skeleton, p_roles, "reset");
}

void ClipIdlePreview::replace(const Ref<AnimationLibrary> &p_library, const String &p_suffix, const Ref<Animation> &p_clip) {
	const String name = base + p_suffix;
	if (p_library->has_animation(name)) {
		p_library->remove_animation(name);
	}
	p_library->add_animation(name, p_clip);
}

void ClipIdlePreview::bake(const Ref<AnimationLibrary> &p_library, Skeleton3D *p_skeleton, const Dictionary &p_roles, const String &p_edited) {
	const Ref<Animation> source = p_library->get_animation(base);
	const bool all = p_edited == "reset";
	const auto to_local = [&](const String &p_role, const Vector3 &p_axis) {
		return p_skeleton->get_bone_global_rest(clip_bone(p_skeleton, p_roles, p_role)).basis.inverse().xform(p_axis);
	};
	if (all || p_edited == "depth") {
		PackedStringArray chest;
		for (const char *role : { "Spine", "Spine1", "Spine2", "LeftShoulder", "RightShoulder", "LeftArm", "RightArm", "Neck" }) {
			if (p_roles.has(role)) {
				chest.push_back(p_roles[role]);
			}
		}
		replace(p_library, "_deep", IdleVariationNative::bake_deep(source, chest, setting("depth")));
	}
	PackedStringArray bones; // the spine rolls toward a shoulder; the neck and the upper arms against it, so the eyes stay level and the fingers clear
	PackedVector3Array axes;
	PackedFloat32Array weights;
	const Vector3 across = rest_origin(p_skeleton, clip_bone(p_skeleton, p_roles, "LeftArm")) - rest_origin(p_skeleton, clip_bone(p_skeleton, p_roles, "RightArm"));
	const Vector3 axis = Vector3(0, 1, 0).cross(across).normalized();
	const std::pair<const char *, double> sway[] = { { "Spine", 0.65 }, { "Spine1", 0.35 }, { "Neck", -0.8 }, { "LeftArm", -0.43 }, { "RightArm", -0.43 } };
	for (const auto &one : sway) {
		if (clip_bone(p_skeleton, p_roles, one.first) >= 0) {
			bones.push_back(p_roles[one.first]);
			axes.push_back(to_local(one.first, axis).normalized());
			weights.push_back(one.second);
		}
	}
	for (int side : { -1, 1 }) {
		const String suffix = side > 0 ? "_left" : "_right";
		if (all || p_edited == "turn") {
			replace(p_library, suffix, IdleVariationNative::bake_turn(source, p_roles.get("Neck", ""), p_roles.get("Head", ""), to_local("Neck", Vector3(0, 1, 0)), to_local("Head", Vector3(0, 1, 0)), setting("turn"), side));
		}
		if (all || p_edited == "sway") {
			replace(p_library, String("_sway") + suffix, IdleVariationNative::bake_sway(source, bones, axes, weights, setting("sway"), side));
		}
	}
}

double ClipIdlePreview::tune(const String &p_edited, AnimationPlayer *p_player, Skeleton3D *p_skeleton, const Dictionary &p_roles) {
	const double time = p_player->get_current_animation_position();
	String suffix = String(p_player->get_current_animation()).trim_prefix(base);
	if (p_edited == "deep_gap") {
		variation->reschedule_deep();
		return duration;
	}
	if (p_edited == "turn_gap") {
		variation->reschedule_turn();
		return duration;
	}
	if (p_edited == "chance") {
		return duration;
	}
	if (p_edited == "normal") {
		suffix = "";
	} else if (p_edited == "deep" || p_edited == "depth") {
		suffix = "_deep";
	} else if (p_edited == "turn") {
		suffix = suffix == "_right" ? "_right" : "_left";
	} else if (p_edited == "sway") {
		suffix = suffix.begins_with("_sway") ? suffix : variation->get_sway_side();
	} else if (p_edited == "reset") {
		suffix = "";
		variation->reschedule_first();
	}
	if (p_edited == "depth" || p_edited == "turn" || p_edited == "sway" || p_edited == "reset") {
		p_player->stop();
		bake(p_player->get_animation_library(""), p_skeleton, p_roles, p_edited);
	}
	duration = setting(suffix == "_deep" ? "deep" : "normal");
	p_player->play(base + suffix, 0.0, p_player->get_animation(base)->get_length() / duration);
	p_player->seek(time, true);
	last_time = time;
	return duration;
}

double ClipIdlePreview::update(AnimationPlayer *p_player) {
	const double time = p_player->get_current_animation_position();
	double seconds = 0.0;
	if (time < last_time) {
		const Dictionary breath = variation->next_breath();
		seconds = duration = breath["seconds"];
		p_player->play(base + String(breath["suffix"]), 0.0, p_player->get_current_animation_length() / seconds);
		p_player->seek(time, true);
	}
	last_time = time;
	return seconds;
}

String ClipIdlePreview::readout(AnimationPlayer *p_player) const {
	const double t = p_player->get_current_animation_position() / p_player->get_current_animation_length();
	const String suffix = String(p_player->get_current_animation()).trim_prefix(base);
	const bool deep = suffix == "_deep";
	const String side = suffix.ends_with("_left") ? "Left" : "Right";
	String head = "None", sway = "Centered";
	if (suffix.begins_with("_sway")) {
		sway = vformat(String::utf8("%s  %.1f°"), side, setting("sway") * IdleVariationNative::sway_amount(t));
	} else if (suffix == "_left" || suffix == "_right") {
		head = vformat(String::utf8("%s  %.1f°"), side, setting("turn") * IdleVariationNative::turn_amount(t));
	}
	const int cycle = variation->get_cycle();
	const int deep_cycle = cycle + variation->get_until_deep();
	int turn_cycle = cycle + MAX(1, variation->get_until_turn());
	if (turn_cycle == deep_cycle) {
		turn_cycle += 1; // (a deep breath goes first)
	}
	String text = vformat(String::utf8("Breath %d   ·   %s   ·   %s"), cycle, deep ? "Deep" : "Normal", t < 0.5 ? "Inhale" : "Exhale");
	text += vformat(String::utf8("\n%.1f / %.1f s   ·   %.1f breaths/min"), t * duration, duration, 60.0 / duration);
	text += vformat(String::utf8("\nChest motion  %.1f×     Head turn  %s"), deep ? setting("depth") : 1.0, head);
	text += String("\nBody sway  ") + sway;
	return text + vformat("\nNext deep breath  #%d     Next turn  #%d", deep_cycle, turn_cycle);
}

// ---- the source skeleton

ClipRawSkeleton::ClipRawSkeleton() {
	player = memnew(AnimationPlayer);
	add_child(player);
}

void ClipRawSkeleton::_ready() {
	player->set_root_node(NodePath(".."));
	player->set_callback_mode_process(AnimationMixer::ANIMATION_CALLBACK_MODE_PROCESS_MANUAL);
}

void ClipRawSkeleton::load_source(const String &p_path) {
	player->stop();
	if (player->has_animation_library("")) {
		player->remove_animation_library("");
	}
	if (skeleton != nullptr) {
		memdelete(skeleton);
	}
	const Dictionary source = SmplxJsonSource::load_clip(p_path);
	skeleton = Object::cast_to<Skeleton3D>(source["skeleton"]);
	add_child(skeleton);
	const Ref<Animation> clip = source["animation"];
	clip->set_loop_mode(Animation::LOOP_LINEAR);
	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation("source", clip);
	player->add_animation_library("", library);
	player->play("source");
	if (joints.empty()) {
		build_markers();
	}
	update_pose(0.0);
}

void ClipRawSkeleton::build_markers() {
	for (int i = 0; i < 22; i++) { // the 22 joints of the body the loader animates
		const String bone = skeleton->get_bone_name(i);
		const Color color = Color::html(bone.begins_with("left_") ? "47d8eb" : (bone.begins_with("right_") ? "ff8060" : "f5ce86"));
		Ref<SphereMesh> ball;
		ball.instantiate();
		ball->set_radius(bone == "head" ? 0.095 : 0.036);
		ball->set_height(ball->get_radius() * 2.0);
		joints.push_back(marker(ball, color));
		Ref<CylinderMesh> link;
		link.instantiate();
		link->set_top_radius(0.023);
		link->set_bottom_radius(0.023);
		link->set_height(1.0);
		links.push_back(marker(link, color));
	}
	links[0]->set_visible(false);
}

MeshInstance3D *ClipRawSkeleton::marker(const Ref<PrimitiveMesh> &p_shape, const Color &p_color) {
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_albedo(p_color);
	material->set_feature(BaseMaterial3D::FEATURE_EMISSION, true);
	material->set_emission(p_color * 0.28);
	p_shape->set_material(material);
	MeshInstance3D *mesh = memnew(MeshInstance3D);
	mesh->set_mesh(p_shape);
	add_child(mesh);
	return mesh;
}

void ClipRawSkeleton::update_pose(double p_delta) {
	player->advance(p_delta);
	for (size_t i = 0; i < joints.size(); i++) {
		const Vector3 point = skeleton->get_bone_global_pose(i).origin;
		joints[i]->set_position(point);
		const int parent = skeleton->get_bone_parent(i);
		if (parent < 0) {
			continue;
		}
		const Vector3 start = joints[parent]->get_position();
		const Vector3 offset = point - start;
		links[i]->set_visible(!offset.is_zero_approx());
		if (!offset.is_zero_approx()) {
			Basis basis(Quaternion(Vector3(0, 1, 0), offset.normalized()));
			basis.set_column(1, basis.get_column(1) * offset.length());
			links[i]->set_transform(Transform3D(basis, (start + point) * 0.5));
		}
	}
}

// ---- the hands on the knees

void ClipHandOrient::setup(Skeleton3D *p_skeleton, const int p_hands[2], const int p_fingers[2], const int p_knees[2], const int p_hips[2]) {
	for (int i = 0; i < 2; i++) {
		hands[i] = p_hands[i];
		knees[i] = p_knees[i];
		hips[i] = p_hips[i];
		const Transform3D rest = p_skeleton->get_bone_global_rest(hands[i]);
		const Basis to_hand = rest.basis.inverse();
		const Vector3 finger = to_hand.xform((rest_origin(p_skeleton, p_fingers[i]) - rest.origin).normalized());
		Vector3 palm = to_hand.xform(Vector3(0, -1, 0)); // (at rest the arms are out and the palms face down)
		palm = (palm - finger * palm.dot(finger)).normalized();
		local[i].set_columns(finger, palm, finger.cross(palm));
	}
}

void ClipHandOrient::_process_modification_with_delta(double) {
	Skeleton3D *skeleton = get_skeleton();
	if (skeleton == nullptr || hands[0] < 0) {
		return;
	}
	const Vector3 across = (skeleton->get_bone_global_pose(hips[0]).origin - skeleton->get_bone_global_pose(hips[1]).origin).normalized();
	for (int i = 0; i < 2; i++) {
		const Vector3 along = (skeleton->get_bone_global_pose(knees[i]).origin - skeleton->get_bone_global_pose(hips[i]).origin).normalized();
		Vector3 top = along.cross(across * (i == 0 ? 1.0 : -1.0)).normalized(); // the upper side of the thigh
		if (top.y < 0.0) {
			top = -top;
		}
		const Vector3 fingers = (along + Vector3(0, -1, 0) * 0.12).normalized(); // (how far they hang over the knee)
		const Vector3 palm = (-top + fingers * top.dot(fingers)).normalized();
		Basis wanted;
		wanted.set_columns(fingers, palm, fingers.cross(palm));
		skeleton->set_bone_global_pose(hands[i], Transform3D(wanted * local[i].inverse(), skeleton->get_bone_global_pose(hands[i]).origin));
	}
}

// Where the reference (a crouch idle filmed and run through GVHMR, in the frame of tools/gvhmr/pose_summary.py) has the hands and the elbows: from the knee of the same side, in leg
// lengths, x to the character's left, y up, z forward. It is not symmetric: the left hand is over its knee, the right one on its thigh toward the hip.
const Vector3 WRIST_FROM_KNEE[2] = { Vector3(-0.166, 0.155, 0.231), Vector3(-0.072, 0.006, -0.202) };
const Vector3 ELBOW_FROM_KNEE[2] = { Vector3(0.007, 0.157, -0.029), Vector3(-0.020, 0.259, -0.369) };
constexpr double THIGH_RADIUS = 0.10; // m
constexpr double SHIN_RADIUS = 0.08;
constexpr double HAND_CLEARANCE = 0.055; // m: half a hand's thickness at the wrist

void ClipHandIk::setup(Skeleton3D *p_skeleton, const Dictionary &p_roles, AnimationPlayer *p_player, const String &p_clip) {
	skeleton = p_skeleton;
	player = p_player;
	clip = p_clip;
	const char *const parts[PARTS] = { "Arm", "ForeArm", "Hand", "UpLeg", "Leg", "Foot" };
	for (int side = 0; side < 2; side++) {
		for (int part = 0; part < PARTS; part++) {
			bones[side][part] = clip_bone(skeleton, p_roles, String(SIDES[side]) + parts[part]);
		}
		if (bones[side][HAND] < 0 || bones[side][SHIN] < 0) {
			UtilityFunctions::push_warning("ClipHandIk: the skeleton has no arm or leg bones for ", SIDES[side]);
			return;
		}
	}
	ik = Object::cast_to<SkeletonModifier3D>(ClassDBSingleton::get_singleton()->instantiate("TwoBoneIK3D")); // (by name: the godot-cpp headers are of an older engine)
	ERR_FAIL_NULL(ik);
	ik->set_name("HandsOnKnees");
	skeleton->add_child(ik);
	ik->set("setting_count", 2);
	int hands[2], fingers[2], knees[2], hips[2];
	for (int side = 0; side < 2; side++) {
		const auto marker = [&](const String &p_name) {
			Marker3D *made = memnew(Marker3D);
			made->set_name(SIDES[side] + p_name);
			skeleton->add_child(made);
			return made;
		};
		targets[side] = marker("HandTarget");
		poles[side] = marker("ElbowPole");
		ik->call("set_root_bone_name", side, skeleton->get_bone_name(bones[side][ARM]));
		ik->call("set_middle_bone_name", side, skeleton->get_bone_name(bones[side][FOREARM]));
		ik->call("set_end_bone_name", side, skeleton->get_bone_name(bones[side][HAND]));
		ik->call("set_target_node", side, ik->get_path_to(targets[side]));
		ik->call("set_pole_node", side, ik->get_path_to(poles[side]));
		hands[side] = bones[side][HAND];
		knees[side] = bones[side][SHIN];
		hips[side] = bones[side][THIGH];
		fingers[side] = skeleton->find_bone(String(skeleton->get_bone_name(hands[side])) + "Middle1");
		if (fingers[side] < 0) {
			const PackedInt32Array children = skeleton->get_bone_children(hands[side]);
			fingers[side] = children.is_empty() ? hands[side] : children[0];
		}
	}
	ik->set_active(false);
	orient = memnew(ClipHandOrient); // (modifiers run in the order they are children of the skeleton: after the IK)
	orient->set_name("HandsOnThighs");
	skeleton->add_child(orient);
	orient->setup(skeleton, hands, fingers, knees, hips);
	orient->set_active(false);
	if (OS::get_singleton()->get_cmdline_user_args().has("hand-report")) {
		skeleton->connect("skeleton_updated", callable_mp(this, &ClipHandIk::report));
	}
}

double ClipHandIk::leg_length(int p_side) const {
	const Vector3 knee = at(p_side, SHIN);
	return knee.distance_to(at(p_side, THIGH)) + knee.distance_to(at(p_side, FOOT));
}

void ClipHandIk::_process(double) {
	if (ik == nullptr || orient == nullptr) {
		return;
	}
	const bool showing = String(player->get_current_animation()).get_file() == clip;
	ik->set_active(showing);
	orient->set_active(showing);
	if (!showing) {
		return;
	}
	// (read from the last frame's pose: one frame behind is fine for an idle)
	const Vector3 across = at(0, THIGH) - at(1, THIGH);
	const Vector3 forward = across.cross(Vector3(0, 1, 0)).normalized();
	const Vector3 left = across.normalized();
	for (int side = 0; side < 2; side++) {
		const double leg = leg_length(side);
		const auto placed = [&](const Vector3 &p_from_knee) {
			return at(side, SHIN) + (left * p_from_knee.x + Vector3(0, 1, 0) * p_from_knee.y + forward * p_from_knee.z) * leg;
		};
		targets[side]->set_position(clear_of_legs(placed(WRIST_FROM_KNEE[side])));
		poles[side]->set_position(placed(ELBOW_FROM_KNEE[side]));
	}
}

// A point pushed out of both legs (a thigh and a shin each, as capsules).
Vector3 ClipHandIk::clear_of_legs(Vector3 p_point) const {
	for (int pass = 0; pass < 2; pass++) { // (out of one leg it may be in the other)
		for (int side = 0; side < 2; side++) {
			for (int part = THIGH; part <= SHIN; part++) {
				if (part == SHIN && bones[side][FOOT] < 0) {
					continue;
				}
				const Vector3 closest = Geometry3D::get_singleton()->get_closest_point_to_segment(p_point, at(side, part), at(side, part + 1));
				const Vector3 away = p_point - closest;
				const double wanted = (part == THIGH ? THIGH_RADIUS : SHIN_RADIUS) + HAND_CLEARANCE;
				if (away.length() < wanted) {
					p_point = closest + (away.length() > 1e-5 ? away.normalized() : Vector3(0, 1, 0)) * wanted;
				}
			}
		}
	}
	return p_point;
}

void ClipHandIk::report() {
	const uint64_t now = Time::get_singleton()->get_ticks_msec();
	if (!ik->is_active() || now - reported < 500) {
		return;
	}
	reported = now;
	double worst = 1e9;
	String worst_name;
	int hand_bones = 0;
	for (int bone = 0; bone < skeleton->get_bone_count(); bone++) {
		const String name = skeleton->get_bone_name(bone);
		if (!name.contains("Hand")) {
			continue;
		}
		hand_bones++;
		const Vector3 point = skeleton->get_bone_global_pose(bone).origin;
		for (int side = 0; side < 2; side++) {
			for (int part = THIGH; part <= SHIN; part++) {
				const Vector3 closest = Geometry3D::get_singleton()->get_closest_point_to_segment(point, at(side, part), at(side, part + 1));
				const double gap = point.distance_to(closest) - (part == THIGH ? THIGH_RADIUS : SHIN_RADIUS);
				if (gap < worst) {
					worst = gap;
					worst_name = vformat("%s vs %s", name, SIDES[side]);
				}
			}
		}
	}
	const Vector3 left = (at(0, THIGH) - at(1, THIGH)).normalized();
	const Vector3 forward = left.cross(Vector3(0, 1, 0)).normalized();
	for (int side = 0; side < 2; side++) {
		const double leg = leg_length(side);
		const auto placed = [&](int p_part) {
			const Vector3 from = at(side, p_part) - at(side, SHIN);
			return vformat("(left %.2f up %.2f fwd %.2f)", from.dot(left) / leg, from.y / leg, from.dot(forward) / leg);
		};
		UtilityFunctions::print(vformat("HANDIK %s wrist from the knee %s wanted %s | elbow %s wanted %s", SIDES[side], placed(HAND), WRIST_FROM_KNEE[side], placed(FOREARM), ELBOW_FROM_KNEE[side]));
	}
	UtilityFunctions::print(vformat("HANDIK clearance worst %.3f m (%s) over %d hand bones", worst, worst_name, hand_bones));
}

void ClipBodyStub::_bind_methods() {
	ClassDB::bind_method(D_METHOD("resolve_bone_name", "role"), &ClipBodyStub::resolve_bone_name);
	ClassDB::bind_method(D_METHOD("get_character"), &ClipBodyStub::get_character);
	ClassDB::bind_method(D_METHOD("get_anim_player"), &ClipBodyStub::get_anim_player);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "character", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_character");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "anim_player", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_anim_player");
}

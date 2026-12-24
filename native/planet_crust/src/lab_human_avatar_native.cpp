// HumanAvatarProfile and HumanAvatarShot (lab_human_rig_native.h).

#include "lab_human_rig_native.h"

#include "human_avatar_native.h"
#include "humanoid_retargeter_native.h"
#include "lab_human_tools_native.h"
#include "player_body_native.h"

#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

LabTask HumanAvatarProfile::play() {
	const bool async = lab_flag("--async");
	const uint64_t start = Time::get_singleton()->get_ticks_msec();
	Node3D *avatar = HumanAvatar::build_saved(lab_argument("--character", "avatar_male"), "user://characters", lab_flag("--cloth"), async);
	UtilityFunctions::print("HUMAN_AVATAR_PROFILE total ", Time::get_singleton()->get_ticks_msec() - start, " ms ", avatar == nullptr ? "(null)" : "");
	if (avatar != nullptr) {
		add_child(avatar);
	}
	if (async && avatar != nullptr) {
		int waited = 0;
		while (avatar->find_child("HairAttachment", true, false) == nullptr && waited < 1200) {
			co_await lab_process_frame(this);
			waited++;
		}
		UtilityFunctions::print("HUMAN_AVATAR_PROFILE hair attached after ", Time::get_singleton()->get_ticks_msec() - start, " ms (", waited, " frames)");
	}
	get_tree()->quit();
}

void HumanAvatarShot::_ready() {
	const String name = lab_argument("--character", "avatar_test");
	out = lab_argument("--out");
	ual = lab_argument("--ual");
	walk = lab_flag("--walk") || !ual.is_empty();
	playing = lab_flag("--play");
	walk_time = lab_argument("--time", "0.4").to_float();
	Node3D *avatar = HumanAvatar::build_saved(name, "user://characters", lab_flag("--cloth"));
	if (avatar == nullptr) {
		UtilityFunctions::print("HUMAN_AVATAR_SHOT no character ", name);
		set_process(false);
		get_tree()->quit(1);
		return;
	}
	add_child(avatar);
	avatar->set_rotation_degrees(Vector3(0.0, lab_argument("--yaw", "0").to_float(), 0.0));
	Ref<Environment> air;
	air.instantiate();
	air->set_background(Environment::BG_COLOR);
	air->set_bg_color(Color(0.55, 0.62, 0.72));
	air->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
	air->set_ambient_light_color(Color(0.7, 0.72, 0.78));
	air->set_ambient_light_energy(0.6);
	WorldEnvironment *environment = memnew(WorldEnvironment);
	environment->set_environment(air);
	add_child(environment);
	DirectionalLight3D *sun = memnew(DirectionalLight3D);
	sun->set_rotation_degrees(Vector3(-40.0, 35.0, 0.0));
	sun->set_param(Light3D::PARAM_ENERGY, 1.2);
	add_child(sun);
	camera = memnew(Camera3D);
	add_child(camera);
	skeleton = lab_first<Skeleton3D>(avatar);
	const double head = skeleton->get_bone_global_rest(skeleton->find_bone("mixamorig_Head")).origin.y;
	double eye = head * 0.55, away = head * 1.5, aim = head * 0.52;
	if (lab_flag("--hips")) {
		eye = aim = head * 0.5;
		eye = head * 0.52;
		away = head * 0.75;
	} else if (lab_flag("--torso")) { // the arms and chest
		eye = aim = head * 0.85;
		away = head;
	} else if (lab_flag("--face")) {
		eye = aim = head + 0.05;
		away = 0.75;
	}
	camera->look_at_from_position(Vector3(0.0, eye, away), Vector3(0.0, aim, 0.0));
	camera->make_current();
	get_window()->set_size(Vector2i(1280, 960));
	if (lab_flag("--pose")) {
		const auto turn = [this](const char *p_bone, const Vector3 &p_axis, double p_degrees) {
			const int bone = skeleton->find_bone(p_bone);
			skeleton->set_bone_pose_rotation(bone, skeleton->get_bone_rest(bone).basis.get_rotation_quaternion() * Quaternion(p_axis, Math::deg_to_rad(p_degrees)));
		};
		turn("mixamorig_LeftArm", Vector3(0, 0, -1), 70.0);
		turn("mixamorig_RightArm", Vector3(0, 0, -1), -70.0);
		turn("mixamorig_LeftLeg", Vector3(1, 0, 0), -60.0);
	}
}

// The clip the way the game retargets it, onto the avatar's own bone names.
Ref<Animation> HumanAvatarShot::make_animation() {
	const String path = !ual.is_empty() ? (ual.begins_with("res://") ? ual : PlayerBody::ual_path()) : lab_argument("--clip", "res://assets/models/action_adventure_pack/walking.fbx"); // (--ual=res://...scn: a scene made by tools/uasset_anim)
	Node *scene = lab_scene(path);
	const AnimationPlayer *clips = lab_first<AnimationPlayer>(scene);
	Skeleton3D *source_skeleton = lab_first<Skeleton3D>(scene);
	Ref<Animation> source;
	const TypedArray<StringName> libraries = clips->get_animation_library_list();
	for (int64_t i = 0; i < libraries.size(); i++) {
		const Ref<AnimationLibrary> library = clips->get_animation_library(libraries[i]);
		const TypedArray<StringName> names = library->get_animation_list();
		if (!ual.is_empty()) {
			if (ual.begins_with("res://") && names.size() > 0) {
				source = library->get_animation(names[0]);
			} else if (library->has_animation(ual)) {
				source = library->get_animation(ual);
			}
			continue;
		}
		for (int64_t k = 0; k < names.size(); k++) {
			if (names[k] != Variant("RESET")) {
				source = library->get_animation(names[k]);
			}
		}
	}
	Dictionary map;
	for (int bone = 0; bone < skeleton->get_bone_count(); bone++) {
		const String bone_name = skeleton->get_bone_name(bone);
		if (bone_name.begins_with("mixamorig_")) {
			map[bone_name.trim_prefix("mixamorig_")] = bone_name;
		}
	}
	Ref<Animation> made;
	if (!ual.is_empty()) {
		made = HumanoidRetargeter::retarget_clip(source_skeleton, source, skeleton, HumanoidRetargeter::build_bone_map_config(PlayerBody::bone_map(), map), false);
		UtilityFunctions::print("HUMAN_AVATAR_SHOT ual ", ual, " length ", made->get_length(), " tracks ", made->get_track_count());
	} else {
		const Variant prefix = HumanoidRetargeter::detect_bone_prefix(source_skeleton);
		UtilityFunctions::print("HUMAN_AVATAR_SHOT prefix ", prefix, " source bones ", source_skeleton->get_bone_count(), " clip ", source->get_path(), " tracks ", source->get_track_count());
		const Ref<HumanoidBoneMapConfig> config = UniversalAnimationPools::mixamo_to_target_map_config(prefix.get_type() != Variant::NIL ? String(prefix) : String("mixamorig_"), map);
		made = HumanoidRetargeter::retarget_clip(source_skeleton, source, skeleton, config, true, false);
		HumanoidRetargeter::make_clip_in_place(made);
	}
	memdelete(scene);
	return made;
}

void HumanAvatarShot::apply_pose() {
	if (!walk) {
		return;
	}
	const bool first = animation.is_null();
	if (first) {
		animation = make_animation();
	}
	for (int track = 0; track < animation->get_track_count(); track++) {
		const int bone = skeleton->find_bone(animation->track_get_path(track).get_subname(0));
		if (bone < 0) {
			continue;
		}
		if (animation->track_get_type(track) == Animation::TYPE_ROTATION_3D) {
			skeleton->set_bone_pose_rotation(bone, animation->rotation_track_interpolate(track, walk_time));
		} else if (animation->track_get_type(track) == Animation::TYPE_POSITION_3D) {
			skeleton->set_bone_pose_position(bone, animation->position_track_interpolate(track, walk_time));
		}
	}
	if (playing) { // the camera goes with the hips
		const Vector3 hips = skeleton->get_global_transform().xform(skeleton->get_bone_global_pose(skeleton->find_bone("mixamorig_Hips")).origin);
		if (camera_offset == Vector3()) {
			camera_offset = camera->get_global_position() - hips;
		}
		camera->set_global_position(hips + camera_offset);
	}
	if (first) {
		report();
	}
}

void HumanAvatarShot::report() const {
	const auto pose = [this](const char *p_bone) { return skeleton->get_bone_global_pose(skeleton->find_bone(p_bone)); };
	if (ual.is_empty()) {
		const int leg = skeleton->find_bone("mixamorig_LeftUpLeg");
		UtilityFunctions::print("HUMAN_AVATAR_SHOT walk tracks ", animation->get_track_count(), " lleg ", skeleton->get_bone_pose_rotation(leg), " rest ", skeleton->get_bone_rest(leg).basis.get_rotation_quaternion());
		return;
	}
	for (const char *bone : { "mixamorig_Hips", "mixamorig_Spine2", "mixamorig_Head" }) {
		UtilityFunctions::print("HUMAN_AVATAR_SHOT ", bone, " yaw/pitch/roll deg ", (pose(bone).basis.get_euler(EulerOrder::EULER_ORDER_YXZ) * (real_t)(180.0 / Math_PI)).snapped(Vector3(0.1, 0.1, 0.1)));
	}
	static const char *const PAIRS[][3] = { { "mixamorig_LeftUpLeg", "mixamorig_RightUpLeg", "pelvis" }, { "mixamorig_LeftArm", "mixamorig_RightArm", "shoulders" }, { "mixamorig_LeftFoot", "mixamorig_RightFoot", "feet" } };
	for (const auto &pair : PAIRS) {
		const Vector3 line = pose(pair[0]).origin - pose(pair[1]).origin;
		UtilityFunctions::print("HUMAN_AVATAR_SHOT facing ", pair[2], " turned ", Math::snapped(Math::rad_to_deg(Math::atan2((double)line.z, -(double)line.x)), 0.1), " deg from straight ahead");
	}
}

void HumanAvatarShot::_process(double) {
	frames++;
	const Ref<ViewportTexture> view = get_viewport()->get_texture();
	if (!playing) {
		if (frames == 5) {
			apply_pose();
		}
		if (frames == 30 && !out.is_empty()) {
			view->get_image()->save_png(out);
			UtilityFunctions::print("HUMAN_AVATAR_SHOT saved ", out);
			get_tree()->quit();
		}
		return;
	}
	if (frames >= 5) {
		walk_time = Math::fposmod((frames - 5) / 60.0, animation.is_valid() ? (double)animation->get_length() : 1.0);
		apply_pose();
	}
	const int first = ual.is_empty() ? 91 : 8, step = ual.is_empty() ? 7 : 5;
	if (frames >= first && (frames - first) % step == 0 && !out.is_empty()) {
		view->get_image()->save_png(out.replace(".png", vformat("_%d.png", frames)));
		if (frames >= first + step * (ual.is_empty() ? 7 : 14)) {
			get_tree()->quit();
		}
	}
}

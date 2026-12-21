#include "rig_map_native.h"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/core/class_db.hpp>

#include <algorithm>
#include <initializer_list>

using namespace godot;

namespace {

Dictionary role(const String &p_role, const String &p_label, std::initializer_list<String> p_aliases) {
	Array aliases;
	for (const String &alias : p_aliases) {
		aliases.push_back(alias);
	}
	Dictionary out;
	out["role"] = p_role;
	out["label"] = p_label;
	out["aliases"] = aliases;
	return out;
}

String normalize_bone_name(const String &p_value) {
	String normalized = p_value.to_lower();
	for (const char *separator : { "mixamorig", "bone", "def", "bip", "_", "-", ".", ":", " " }) {
		normalized = normalized.replace(separator, "");
	}
	if (normalized.begins_with("b")) {
		normalized = normalized.trim_prefix("b");
	}
	return normalized;
}

int match_score(const String &p_value, const Array &p_aliases) {
	int score = -1;
	for (int index = 0; index < p_aliases.size(); index++) {
		const String alias = p_aliases[index];
		if (p_value == alias) {
			score = std::max(score, 100);
		} else if (p_value.ends_with(alias)) {
			score = std::max(score, 90);
		} else if (p_value.contains(alias)) {
			score = std::max(score, 80);
		}
	}
	return score;
}

} // namespace

void HumanoidRigMap::_bind_methods() {
	ClassDB::bind_static_method("HumanoidRigMap", D_METHOD("required_roles"), &HumanoidRigMap::required_roles);
	ClassDB::bind_static_method("HumanoidRigMap", D_METHOD("all_roles"), &HumanoidRigMap::all_roles);
	ClassDB::bind_static_method("HumanoidRigMap", D_METHOD("required_count"), &HumanoidRigMap::required_count);
	ClassDB::bind_static_method("HumanoidRigMap", D_METHOD("mapped_required_count", "mapping"), &HumanoidRigMap::mapped_required_count);
	ClassDB::bind_static_method("HumanoidRigMap", D_METHOD("auto_map", "skeleton"), &HumanoidRigMap::auto_map);
	ClassDB::bind_static_method("HumanoidRigMap", D_METHOD("full_map_from_prefix", "skeleton", "prefix"), &HumanoidRigMap::full_map_from_prefix);
	ClassDB::bind_static_method("HumanoidRigMap", D_METHOD("load_profile", "model_path"), &HumanoidRigMap::load_profile);
	ClassDB::bind_static_method("HumanoidRigMap", D_METHOD("profile_path", "model_path"), &HumanoidRigMap::profile_path);
	ClassDB::bind_static_method("HumanoidRigMap", D_METHOD("mixamo_bone_map_config", "bone_prefix"), &HumanoidRigMap::mixamo_bone_map_config);
}

Array HumanoidRigMap::required_roles() {
	Array roles;
	roles.push_back(role("Hips", "Hips", { "hips", "pelvis" }));
	roles.push_back(role("Spine1", "Chest", { "spine1", "spine", "chest" }));
	roles.push_back(role("Spine2", "Upper chest", { "spine2", "upperchest", "chest2", "chest" }));
	roles.push_back(role("Neck", "Neck", { "neck" }));
	roles.push_back(role("Head", "Head", { "head" }));
	roles.push_back(role("LeftShoulder", "Left shoulder", { "leftshoulder", "shoulderl", "lshoulder" }));
	roles.push_back(role("LeftArm", "Left upper arm", { "leftarm", "upperarml", "lupperarm" }));
	roles.push_back(role("LeftForeArm", "Left lower arm", { "leftforearm", "forearml", "lowerarml", "lforearm" }));
	roles.push_back(role("LeftHand", "Left hand", { "lefthand", "handl", "lhand" }));
	roles.push_back(role("RightShoulder", "Right shoulder", { "rightshoulder", "shoulderr", "rshoulder" }));
	roles.push_back(role("RightArm", "Right upper arm", { "rightarm", "upperarmr", "rupperarm" }));
	roles.push_back(role("RightForeArm", "Right lower arm", { "rightforearm", "forearmr", "lowerarmr", "rforearm" }));
	roles.push_back(role("RightHand", "Right hand", { "righthand", "handr", "rhand" }));
	roles.push_back(role("LeftUpLeg", "Left upper leg", { "leftupleg", "thighl", "lthigh" }));
	roles.push_back(role("LeftLeg", "Left lower leg", { "leftleg", "shinl", "lshin" }));
	roles.push_back(role("LeftFoot", "Left foot", { "leftfoot", "footl", "lfoot" }));
	roles.push_back(role("RightUpLeg", "Right upper leg", { "rightupleg", "thighr", "rthigh" }));
	roles.push_back(role("RightLeg", "Right lower leg", { "rightleg", "shinr", "rshin" }));
	roles.push_back(role("RightFoot", "Right foot", { "rightfoot", "footr", "rfoot" }));
	return roles;
}

Array HumanoidRigMap::all_roles() {
	Array roles = required_roles();
	roles.push_back(role("Spine", "Additional lower spine (optional)", { "spine", "spine0" }));
	for (const char *side_name : { "Left", "Right" }) {
		const String side = side_name;
		const String side_short = side == "Left" ? "l" : "r";
		roles.push_back(role(side + String("ToeBase"), side + String(" toes (optional)"), { side.to_lower() + String("toebase"), String("toe") + side_short }));
		for (const char *finger_name : { "Thumb", "Index", "Middle", "Ring", "Pinky" }) {
			const String finger = finger_name;
			for (int joint = 1; joint < 5; joint++) {
				const String lower = finger.to_lower();
				const String hbm_finger = finger == "Index" || finger == "Middle" || finger == "Ring" ? lower + String("finger") : lower;
				const String n = String::num_int64(joint);
				roles.push_back(role(side + String("Hand") + finger + n, side + String(" ") + lower + String(" ") + n + String(" (optional)"),
						{ side.to_lower() + String("hand") + lower + n, lower + n + side_short, side_short + lower + n, hbm_finger + String("0") + n + side_short }));
			}
		}
	}
	return roles;
}

int HumanoidRigMap::required_count() {
	return (int)required_roles().size();
}

int HumanoidRigMap::mapped_required_count(const Dictionary &p_mapping) {
	int count = 0;
	const Array roles = required_roles();
	for (int index = 0; index < roles.size(); index++) {
		const Dictionary info = roles[index];
		if (!String(p_mapping.get(info["role"], "")).is_empty()) {
			count++;
		}
	}
	return count;
}

Dictionary HumanoidRigMap::auto_map(Skeleton3D *p_skeleton) {
	Dictionary result;
	Dictionary used;
	const Array roles = all_roles();
	for (int index = 0; index < roles.size(); index++) {
		const Dictionary info = roles[index];
		String best_name;
		int best_score = -1;
		for (int bone = 0; bone < p_skeleton->get_bone_count(); bone++) {
			const String bone_name = p_skeleton->get_bone_name(bone);
			if (used.has(bone_name)) {
				continue;
			}
			const int score = match_score(normalize_bone_name(bone_name), info["aliases"]);
			if (score > best_score) {
				best_score = score;
				best_name = bone_name;
			}
		}
		if (best_score >= 80) {
			result[info["role"]] = best_name;
			used[best_name] = true;
		}
	}
	return result;
}

Dictionary HumanoidRigMap::full_map_from_prefix(Skeleton3D *p_skeleton, const String &p_prefix) {
	Dictionary result;
	const Array roles = required_roles();
	for (int index = 0; index < roles.size(); index++) {
		const Dictionary info = roles[index];
		const String role_name = info["role"];
		const String candidate = p_prefix + role_name;
		if (p_skeleton->find_bone(candidate) >= 0) {
			result[role_name] = candidate;
		}
	}
	for (int bone = 0; bone < p_skeleton->get_bone_count(); bone++) {
		const String bone_name = p_skeleton->get_bone_name(bone);
		if (bone_name.begins_with(p_prefix)) {
			result[bone_name.trim_prefix(p_prefix)] = bone_name;
		}
	}
	return result;
}

String HumanoidRigMap::profile_path(const String &p_model_path) {
	return p_model_path.get_basename() + String(".rig.json");
}

Dictionary HumanoidRigMap::load_profile(const String &p_model_path) {
	const String path = profile_path(p_model_path);
	if (!FileAccess::file_exists(path)) {
		return Dictionary();
	}
	const Ref<FileAccess> file = FileAccess::open(path, FileAccess::READ);
	if (file.is_null()) {
		return Dictionary();
	}
	const Variant parsed = JSON::parse_string(file->get_as_text());
	if (parsed.get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	return ((Dictionary)parsed).get("humanoid_bones", Dictionary());
}

// Human Basic Motions FREE ("B-" prefixed, Blender-rigify convention) onto a numbered-prefix Mixamo skeleton (e.g. "mixamorig7_"), or onto bare names with "".
// The source has 2 spine joints against the target's 3 (its base Spine is left unmapped), and 3 joints a finger against 4 (the leaf tip stays at rest).
Ref<HumanoidBoneMapConfig> HumanoidRigMap::mixamo_bone_map_config(const String &p_prefix) {
	Ref<HumanoidBoneMapConfig> config;
	config.instantiate();
	auto target = [&](const String &p_name) { return StringName(p_prefix + p_name); };
	config->hips_source = StringName("B-hips");
	config->hips_target = target("Hips");
	config->head_source = StringName("B-head");
	config->head_target = target("Head");
	config->shoulder_l_source = StringName("B-shoulder.L");
	config->shoulder_l_target = target("LeftShoulder");
	config->shoulder_r_source = StringName("B-shoulder.R");
	config->shoulder_r_target = target("RightShoulder");
	Array chains;
	for (const bool left : { true, false }) {
		const String side = left ? "Left" : "Right";
		Dictionary chain;
		chain["source_hand"] = left ? "B-hand.L" : "B-hand.R";
		chain["target_shoulder"] = p_prefix + side + String("Shoulder");
		chain["target_arm"] = p_prefix + side + String("Arm");
		chain["target_forearm"] = p_prefix + side + String("ForeArm");
		chain["target_hand"] = p_prefix + side + String("Hand");
		chains.push_back(chain);
	}
	config->arm_chains = chains;
	Dictionary map;
	map[StringName("B-hips")] = target("Hips");
	map[StringName("B-spine")] = target("Spine1");
	map[StringName("B-chest")] = target("Spine2");
	map[StringName("B-neck")] = target("Neck");
	map[StringName("B-head")] = target("Head");
	for (const bool left : { true, false }) {
		const String suffix = left ? "L" : "R";
		const String side = left ? "Left" : "Right";
		auto source = [&](const String &p_name) { return StringName(String("B-") + p_name + String(".") + suffix); };
		map[source("shoulder")] = target(side + String("Shoulder"));
		map[source("upperArm")] = target(side + String("Arm"));
		map[source("forearm")] = target(side + String("ForeArm"));
		map[source("hand")] = target(side + String("Hand"));
		const char *fingers[][2] = { { "indexFinger", "Index" }, { "middleFinger", "Middle" }, { "ringFinger", "Ring" }, { "pinky", "Pinky" }, { "thumb", "Thumb" } };
		for (const auto &finger : fingers) {
			for (int joint = 1; joint < 4; joint++) {
				const String n = String::num_int64(joint);
				map[source(String(finger[0]) + String("0") + n)] = target(side + String("Hand") + String(finger[1]) + n);
			}
		}
		map[source("thigh")] = target(side + String("UpLeg"));
		map[source("shin")] = target(side + String("Leg"));
		map[source("foot")] = target(side + String("Foot"));
		map[source("toe")] = target(side + String("ToeBase"));
	}
	config->bone_map = map;
	return config;
}

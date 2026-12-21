#include "climb_clips_native.h"
#include "humanoid_retargeter_native.h"

#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>

#include <map>
#include <string>
#include <vector>

using namespace godot;

namespace {

const double SETTLE_FROM = 0.45;
const double SETTLE_TO = 0.95;

struct ClipPath {
	std::vector<double> times;
	std::vector<Vector3> offsets;
};
// (plain C++ data: nothing Godot-owned lives in a static)
std::map<std::string, ClipPath> &paths() {
	static std::map<std::string, ClipPath> p;
	return p;
}

std::string key_of(const StringName &p_clip) {
	return String(p_clip).utf8().get_data();
}

Variant call_script_static(const char *p_path, const StringName &p_method, const Variant &p_a, const Variant &p_b = Variant(), const Variant &p_c = Variant(), const Variant &p_d = Variant(), const Variant &p_e = Variant(), const Variant &p_f = Variant(), int p_argc = 1) {
	Ref<Resource> script = ResourceLoader::get_singleton()->load(p_path);
	if (script.is_null()) {
		return Variant();
	}
	switch (p_argc) {
		case 1:
			return script->call(p_method, p_a);
		case 2:
			return script->call(p_method, p_a, p_b);
		default:
			return script->call(p_method, p_a, p_b, p_c, p_d, p_e, p_f);
	}
}

double smoothstep(double p_from, double p_to, double p_x) {
	const double t = Math::clamp((p_x - p_from) / (p_to - p_from), 0.0, 1.0);
	return t * t * (3.0 - 2.0 * t);
}

void move_travel(const StringName &p_clip, const Ref<Animation> &p_anim, const Vector3 &p_stand_hips,
		const Vector3 &p_hang_hips, const Basis &p_frame) {
	const int track = ClimbClips::hips_track(p_anim);
	const Vector3 first = p_frame.xform((Vector3)p_anim->track_get_key_value(track, 0));
	const Vector3 stand = p_frame.xform(p_stand_hips);
	const Vector3 hang = p_frame.xform(p_hang_hips);
	const Basis inverse = p_frame.inverse();
	ClipPath result;
	const bool is_braced = p_clip == ClimbClips::braced();
	const bool is_up = p_clip == ClimbClips::up();
	const bool is_grab = p_clip == ClimbClips::grab();
	for (int key = 0; key < p_anim->track_get_key_count(track); key++) {
		const double time = p_anim->track_get_key_time(track, key);
		const Vector3 real = p_frame.xform((Vector3)p_anim->track_get_key_value(track, key));
		Vector3 pose = hang;
		if (is_braced) {
			pose = stand + (real - first);
		}
		if (is_up) {
			const double settle = smoothstep(SETTLE_FROM, SETTLE_TO, time / p_anim->get_length());
			pose = Vector3(first.x, Math::lerp((double)first.y, (double)stand.y, settle), first.z);
		}
		p_anim->track_set_key_value(track, key, inverse.xform(pose));
		result.times.push_back((double)(float)time);
		result.offsets.push_back(is_braced ? Vector3() : real - pose - (first - (is_grab ? hang : first)));
	}
	paths()[key_of(p_clip)] = result;
}

} // namespace

void ClimbClips::_bind_methods() {
	ClassDB::bind_static_method("ClimbClips", D_METHOD("idle"), &ClimbClips::idle);
	ClassDB::bind_static_method("ClimbClips", D_METHOD("grab"), &ClimbClips::grab);
	ClassDB::bind_static_method("ClimbClips", D_METHOD("up"), &ClimbClips::up);
	ClassDB::bind_static_method("ClimbClips", D_METHOD("down"), &ClimbClips::down);
	ClassDB::bind_static_method("ClimbClips", D_METHOD("braced"), &ClimbClips::braced);
	ClassDB::bind_static_method("ClimbClips", D_METHOD("dir"), &ClimbClips::dir);
	ClassDB::bind_static_method("ClimbClips", D_METHOD("add_to", "library", "skeleton", "humanoid_map", "stand_hips", "owner", "overrides"), &ClimbClips::add_to, DEFVAL(Dictionary()));
	ClassDB::bind_static_method("ClimbClips", D_METHOD("reversed", "anim"), &ClimbClips::reversed);
	ClassDB::bind_static_method("ClimbClips", D_METHOD("retarget", "path", "skeleton", "humanoid_map", "looping"), &ClimbClips::retarget);
	ClassDB::bind_static_method("ClimbClips", D_METHOD("hips_track", "anim"), &ClimbClips::hips_track);
	ClassDB::bind_static_method("ClimbClips", D_METHOD("path", "clip", "time"), &ClimbClips::path);
	ClassDB::bind_static_method("ClimbClips", D_METHOD("length", "clip"), &ClimbClips::length);
}

int ClimbClips::hips_track(const Ref<Animation> &p_anim) {
	if (p_anim.is_null()) {
		return -1;
	}
	for (int track = 0; track < p_anim->get_track_count(); track++) {
		const String p = String(p_anim->track_get_path(track));
		if (p_anim->track_get_type(track) == Animation::TYPE_POSITION_3D && (p.ends_with(":Hips") || p.ends_with(":pelvis") || p.ends_with("_Hips"))) {
			return track;
		}
	}
	return -1;
}

Ref<Animation> ClimbClips::reversed(const Ref<Animation> &p_anim) {
	Ref<Animation> result;
	result.instantiate();
	result->set_length(p_anim->get_length());
	result->set_loop_mode(Animation::LOOP_NONE);
	result->set_step(p_anim->get_step());
	for (int track = 0; track < p_anim->get_track_count(); track++) {
		const int index = result->add_track(p_anim->track_get_type(track));
		result->track_set_path(index, p_anim->track_get_path(track));
		result->track_set_interpolation_type(index, p_anim->track_get_interpolation_type(track));
		result->track_set_interpolation_loop_wrap(index, p_anim->track_get_interpolation_loop_wrap(track));
		result->track_set_enabled(index, p_anim->track_is_enabled(track));
		for (int key = p_anim->track_get_key_count(track) - 1; key >= 0; key--) {
			result->track_insert_key(index, p_anim->get_length() - p_anim->track_get_key_time(track, key), p_anim->track_get_key_value(track, key));
		}
	}
	return result;
}

Ref<Animation> ClimbClips::retarget(const String &p_path, Skeleton3D *p_skeleton, const Dictionary &p_map, bool p_looping) {
	Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(p_path);
	Ref<Animation> result;
	if (scene.is_null()) {
		return result;
	}
	Node *root = scene->instantiate();
	AnimationPlayer *player = Object::cast_to<AnimationPlayer>(root->find_child("AnimationPlayer", true, false));
	Skeleton3D *source = Object::cast_to<Skeleton3D>(root->find_child("Skeleton3D", true, false));
	if (player != nullptr && source != nullptr && !player->get_animation_list().is_empty()) {
		Variant prefix = HumanoidRetargeter::detect_bone_prefix(source);
		Ref<HumanoidBoneMapConfig> config = UniversalAnimationPools::mixamo_to_target_map_config(
				prefix.get_type() == Variant::STRING ? (String)prefix : String("mixamorig_"), p_map);
		Ref<Animation> source_clip = player->get_animation(player->get_animation_list()[0]);
		Ref<Animation> out = HumanoidRetargeter::retarget_clip(source, source_clip, p_skeleton, config, p_looping, false);
		result = out;
		if (result.is_valid()) {
			result->set_loop_mode(p_looping ? Animation::LOOP_LINEAR : Animation::LOOP_NONE);
		}
	}
	memdelete(root);
	return result;
}

bool ClimbClips::add_to(const Ref<AnimationLibrary> &p_library, Skeleton3D *p_skeleton, const Dictionary &p_map,
		const Vector3 &p_stand_hips, Node3D *p_owner, const Dictionary &p_overrides) {
	struct Entry {
		StringName clip;
		const char *file;
	};
	const Entry entries[] = {
		{ idle(), "hanging_idle" },
		{ grab(), "jumping_to_hanging" },
		{ up(), "freehang_climb" },
		{ braced(), "idle_to_braced_hang" },
	};
	Ref<Animation> retargeted[4];
	for (int i = 0; i < 4; i++) {
		Ref<Animation> anim;
		if (p_overrides.has(entries[i].clip)) {
			anim = p_overrides[entries[i].clip];
		}
		if (anim.is_null()) {
			anim = retarget(dir() + String(entries[i].file) + String(".fbx"), p_skeleton, p_map, entries[i].clip == idle());
		}
		if (anim.is_null() || hips_track(anim) < 0) {
			return false;
		}
		retargeted[i] = anim;
	}
	Ref<Animation> idle_anim = retargeted[0];
	const int idle_track = hips_track(idle_anim);
	const Vector3 hang_hips = idle_anim->track_get_key_value(idle_track, 0);
	const int pelvis = p_skeleton->find_bone(String(idle_anim->track_get_path(idle_track)).get_slice(":", 1));
	const int parent = p_skeleton->get_bone_parent(pelvis);
	Basis frame = p_owner->get_global_basis().inverse() * p_skeleton->get_global_basis();
	if (parent >= 0) {
		frame = frame * p_skeleton->get_bone_global_rest(parent).basis;
	}
	for (int i = 0; i < 4; i++) {
		const StringName clip = entries[i].clip;
		Ref<Animation> anim = retargeted[i];
		if (clip != idle()) {
			move_travel(clip, anim, p_stand_hips, hang_hips, frame);
		}
		if (p_library->has_animation(clip)) {
			p_library->remove_animation(clip);
		}
		p_library->add_animation(clip, anim);
		if (clip == up()) {
			if (p_library->has_animation(down())) {
				p_library->remove_animation(down());
			}
			p_library->add_animation(down(), reversed(anim));
		}
	}
	return true;
}

Vector3 ClimbClips::path(const StringName &p_clip, double p_time) {
	auto it = paths().find(key_of(p_clip));
	if (it == paths().end() || it->second.times.empty()) {
		return Vector3();
	}
	const std::vector<double> &times = it->second.times;
	const std::vector<Vector3> &offsets = it->second.offsets;
	if (p_time <= times[0]) {
		return offsets[0];
	}
	for (size_t index = 1; index < times.size(); index++) {
		if (p_time <= times[index]) {
			const double span = times[index] - times[index - 1];
			return offsets[index - 1].lerp(offsets[index], (real_t)((p_time - times[index - 1]) / Math::max(span, 0.0001)));
		}
	}
	return offsets.back();
}

double ClimbClips::length(const StringName &p_clip) {
	auto it = paths().find(key_of(p_clip));
	if (it == paths().end() || it->second.times.empty()) {
		return 0.0;
	}
	return it->second.times.back();
}

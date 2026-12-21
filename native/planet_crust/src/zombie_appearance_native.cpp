#include "zombie_appearance_native.h"
#include "human_avatar_native.h"
#include "unreal_mixamo_native.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <mutex>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/worker_thread_pool.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>
#include <initializer_list>
#include <utility>

using namespace godot;

namespace {

const char *const UAL1 = "res://assets/models/universal_animation_library/UAL1_Standard.glb";
const char *const UAL2 = "res://assets/models/universal_animation_library_2/UAL2_Standard.glb";
const char *const BONE_PREFIX = "mixamorig_";

struct ClipSpec {
	const char *logical;
	const char *source;
	const char *clip;
	bool loops;
};
// logical clip -> source glb, clip in it, loops
const ClipSpec CLIPS[] = {
	{ "idle", UAL2, "Zombie_Idle", true },
	{ "walk", UAL2, "Zombie_Walk_Fwd", true },
	{ "run", UAL1, "Jog_Fwd", true },
	{ "sprint", UAL1, "Sprint", true },
	{ "hit", UAL2, "Hit_Knockback", false },
	{ "hit_head", UAL1, "Hit_Head", false },
	{ "death", UAL1, "Death01", false },
	{ "attack_scratch", UAL2, "Zombie_Scratch", false },
	{ "attack_punch", UAL1, "Punch_Cross", false },
	{ "attack_hook", UAL2, "Melee_Hook", false },
	{ "attack_throw", UAL2, "OverhandThrow", false },
};

const char *const OUTFITS[3] = { "peasant", "villager", "wayfarer" };

std::vector<Node3D *> _built;
std::vector<Node3D *> _made;
int64_t _task_id = -1;
std::mutex _made_mutex;

Dictionary hair(std::initializer_list<std::pair<const char *, double>> p_values) {
	Dictionary d;
	for (const auto &kv : p_values) {
		const String key = kv.first;
		if (key == "strands" || key == "points") {
			d[StringName(key)] = (int)kv.second;
		} else {
			d[StringName(key)] = kv.second;
		}
	}
	return d;
}

// Hair for the dead (copied from the character editor's presets): matted, dirty and greying, at the game's cheapest level of detail.
std::vector<Dictionary> hair_male() {
	return {
		hair({ { "side_trim", 0.6 }, { "length", 0.07 }, { "volume", 1.3 }, { "curl", 0.15 }, { "fringe", 0.8 }, { "sweep", 0.0 }, { "hug", 0.2 }, { "gravity", 0.7 }, { "parting", 0.2 }, { "quiff", 0.2 }, { "swept", 0.0 }, { "strands", 40 }, { "points", 6 } }), // Messy crop
		hair({ { "side_trim", 0.3 }, { "length", 0.11 }, { "volume", 1.7 }, { "curl", 0.3 }, { "fringe", 0.4 }, { "sweep", 0.0 }, { "hug", 0.0 }, { "gravity", 0.3 }, { "parting", 0.1 }, { "quiff", 0.3 }, { "swept", 0.0 }, { "strands", 40 }, { "points", 6 } }), // Bedhead
		hair({ { "side_trim", 0.55 }, { "length", 0.07 }, { "volume", 1.0 }, { "curl", 0.0 }, { "fringe", 0.35 }, { "sweep", 0.0 }, { "hug", 0.7 }, { "gravity", 0.7 }, { "parting", 0.2 }, { "strands", 40 }, { "points", 6 } }), // Short
		hair({ { "side_trim", 0.6 }, { "length", 0.07 }, { "volume", 1.6 }, { "curl", 0.0 }, { "fringe", 0.1 }, { "sweep", 0.0 }, { "hug", 0.0 }, { "gravity", 0.05 }, { "parting", 0.0 }, { "quiff", 0.0 }, { "swept", 0.0 }, { "spike", 0.75 }, { "strands", 40 }, { "points", 7 } }), // Spiky
	};
}

std::vector<Dictionary> hair_female() {
	return {
		hair({ { "side_trim", 0.0 }, { "length", 0.3 }, { "volume", 1.1 }, { "curl", 0.18 }, { "fringe", 0.0 }, { "sweep", 0.3 }, { "hug", 0.0 }, { "gravity", 1.0 }, { "parting", 0.5 }, { "quiff", 0.5 }, { "swept", 1.0 }, { "strands", 36 }, { "points", 12 } }), // Long waves
		hair({ { "side_trim", 0.2 }, { "length", 0.12 }, { "volume", 1.7 }, { "curl", 0.6 }, { "fringe", 0.25 }, { "sweep", 0.0 }, { "hug", 0.0 }, { "gravity", 0.55 }, { "parting", 0.2 }, { "quiff", 0.1 }, { "swept", 0.2 }, { "strands", 32 }, { "points", 10 } }), // Shaggy
		hair({ { "side_trim", 0.0 }, { "length", 0.17 }, { "volume", 1.0 }, { "curl", 0.0 }, { "fringe", 0.0 }, { "sweep", 0.0 }, { "hug", 0.0 }, { "gravity", 1.0 }, { "parting", 0.3 }, { "strands", 40 }, { "points", 7 }, { "swept", 0.6 }, { "quiff", 0.5 } }), // Bob
		hair({ { "side_trim", 0.2 }, { "length", 0.14 }, { "volume", 1.3 }, { "curl", 0.1 }, { "fringe", 0.9 }, { "sweep", 0.0 }, { "hug", 0.0 }, { "gravity", 0.9 }, { "parting", 0.0 }, { "quiff", 0.0 }, { "swept", 0.0 }, { "strands", 40 }, { "points", 7 } }), // Mop top
	};
}

Ref<Script> load_script(const char *p_path) {
	return ResourceLoader::get_singleton()->load(p_path);
}
} // namespace

void ZombieAppearance::_bind_methods() {
	ClassDB::bind_static_method("ZombieAppearance", D_METHOD("create", "seed_value"), &ZombieAppearance::create, DEFVAL(0));
	ClassDB::bind_static_method("ZombieAppearance", D_METHOD("prewarm_async"), &ZombieAppearance::prewarm_async);
	ClassDB::bind_static_method("ZombieAppearance", D_METHOD("ready"), &ZombieAppearance::ready);
	ClassDB::bind_static_method("ZombieAppearance", D_METHOD("prewarm"), &ZombieAppearance::prewarm);
	ClassDB::bind_static_method("ZombieAppearance", D_METHOD("clip_map"), &ZombieAppearance::clip_map);
	ClassDB::bind_static_method("ZombieAppearance", D_METHOD("build_variant", "seed_value"), &ZombieAppearance::build_variant);
}

// A fresh zombie body (a copy of one of the variants). The clips are in its AnimationPlayer's "zombie" library.
Node3D *ZombieAppearance::create(int p_seed_value) {
	if (_built.empty()) {
		for (int i = 0; i < VARIANTS; i++) {
			_built.push_back(build_variant(1000 + i * 37));
		}
	}
	Node3D *source = _built[(size_t)std::abs(p_seed_value) % _built.size()];
	return source != nullptr ? Object::cast_to<Node3D>(source->duplicate()) : nullptr;
}

// Starts making the variants on a worker thread (about 2 s each): zombies are only offered once ready().
void ZombieAppearance::prewarm_async() {
	if (_task_id != -1 || !_built.empty()) {
		return;
	}
	_task_id = WorkerThreadPool::get_singleton()->add_task(callable_mp_static(&ZombieAppearance::_build_all_variants), false, "zombie bodies");
}

void ZombieAppearance::_build_all_variants() {
	std::vector<Node3D *> made;
	for (int i = 0; i < VARIANTS; i++) {
		made.push_back(build_variant(1000 + i * 37));
	}
	std::lock_guard<std::mutex> lock(_made_mutex);
	_made = made;
}

// True once the variants exist (adopts them from the worker thread when it has finished).
bool ZombieAppearance::ready() {
	if (!_built.empty()) {
		return true;
	}
	if (_task_id == -1 || !WorkerThreadPool::get_singleton()->is_task_completed(_task_id)) {
		return false;
	}
	WorkerThreadPool::get_singleton()->wait_for_task_completion(_task_id);
	{
		std::lock_guard<std::mutex> lock(_made_mutex);
		_built = _made;
	}
	_task_id = -1;
	return !_built.empty();
}

// Builds all the variants now, on this thread (the tests do).
void ZombieAppearance::prewarm() {
	if (_built.empty()) {
		for (int i = 0; i < VARIANTS; i++) {
			_built.push_back(build_variant(1000 + i * 37));
		}
	}
}

Dictionary ZombieAppearance::clip_map() {
	Dictionary map;
	for (const ClipSpec &spec : CLIPS) {
		map[StringName(spec.logical)] = StringName(String("zombie/") + spec.logical);
	}
	return map;
}

Node3D *ZombieAppearance::build_variant(int p_seed_value) {
	Ref<RandomNumberGenerator> rng;
	rng.instantiate();
	rng->set_seed(p_seed_value);
	// the draw order below is the GDScript's dictionary-literal order: the same seed gives the same zombie
	const String gender = rng->randf() < 0.6f ? "Male" : "Female";
	Dictionary state;
	state["gender"] = gender;
	state["height"] = CLAMP((double)rng->randfn(0.0, 0.35), -1.0, 1.0);
	state["weight"] = CLAMP((double)rng->randfn(-0.25, 0.35), -1.0, 1.0);
	state["muscle"] = CLAMP((double)rng->randfn(-0.2, 0.3), -1.0, 1.0);
	state["face_values"] = Dictionary();
	Dictionary skin;
	skin[StringName("skin_tone")] = rng->randf_range(0.1, 0.6);
	skin[StringName("undertone")] = rng->randf_range(-0.3, 0.2);
	skin[StringName("age")] = rng->randf_range(0.4, 0.9);
	skin[StringName("redness")] = 0.05;
	skin[StringName("veins")] = 1.0;
	skin[StringName("eye_shadow")] = 1.0;
	skin[StringName("spots")] = 0.8;
	skin[StringName("tone_variation")] = 0.25;
	state["skin_values"] = skin;
	state["skin_file"] = "";
	state["clothes"] = String(OUTFITS[((std::max(p_seed_value - 1000, 0)) / 37) % 3]);
	state["hair_style"] = _hair_for(gender, rng);
	state["hair_color"] = Color(0.16f, 0.12f, 0.09f).lerp(Color(0.32f, 0.3f, 0.27f), rng->randf());
	state["hair_grey"] = rng->randf_range(0.2, 0.85);
	state["hair_zones"] = Dictionary();
	state["beard_grey"] = 0.5;
	state["beard_ginger"] = 0.0;
	Dictionary flaws;
	flaws["seed"] = (double)(rng->randi() % 10000);
	flaws["imperfection"] = rng->randf_range(0.8, 1.0);
	flaws["wear"] = rng->randf_range(0.8, 1.0);
	state["cloth_flaws"] = flaws;

	Node3D *avatar = HumanAvatar::build(state, 3, false, false);
	if (avatar == nullptr) {
		return nullptr;
	}
	_make_undead(avatar, rng);
	_attach_clips(avatar);
	return avatar;
}

Dictionary ZombieAppearance::_hair_for(const String &p_gender, const Ref<RandomNumberGenerator> &p_rng) {
	const std::vector<Dictionary> presets = p_gender == "Male" ? hair_male() : hair_female();
	return presets[(size_t)(p_rng->randi() % presets.size())].duplicate();
}

// The skin material turned undead: pallor, bruises, dead patches, blood, a different pattern for each body.
void ZombieAppearance::_make_undead(Node3D *p_avatar, const Ref<RandomNumberGenerator> &p_rng) {
	TypedArray<Node> nodes = p_avatar->find_children("*", "MeshInstance3D", true, false);
	for (int i = 0; i < nodes.size(); i++) {
		MeshInstance3D *mesh_node = Object::cast_to<MeshInstance3D>(nodes[i]);
		if (mesh_node == nullptr) {
			continue;
		}
		Ref<ShaderMaterial> material = mesh_node->get_material_override();
		if (material.is_null() || material->get_shader().is_null() || !material->get_shader()->get_code().contains("uniform float decay")) {
			continue;
		}
		material->set_shader_parameter("decay", p_rng->randf_range(0.7, 1.0));
		material->set_shader_parameter("gore", p_rng->randf_range(0.25, 1.0));
		material->set_shader_parameter("decay_seed", p_rng->randf() * 100.0);
		material->set_shader_parameter("sss_strength", 0.12);
		material->set_shader_parameter("oil", 0.0);
		material->set_shader_parameter("fuzz", 0.0);
	}
}

void ZombieAppearance::_attach_clips(Node3D *p_avatar) {
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(p_avatar->find_child("Skeleton3D", true, false));
	if (skeleton == nullptr) {
		return;
	}
	AnimationPlayer *anim_player = Object::cast_to<AnimationPlayer>(p_avatar->find_child("AnimationPlayer", true, false));
	if (anim_player == nullptr) {
		anim_player = memnew(AnimationPlayer);
		anim_player->set_name("AnimationPlayer");
		p_avatar->add_child(anim_player);
	}
	anim_player->set_root_node(anim_player->get_path_to(skeleton->get_parent()));
	Ref<AnimationLibrary> library;
	library.instantiate();
	for (const ClipSpec &spec : CLIPS) {
		Ref<Animation> animation = UnrealMixamoAnimation::retarget_clip(spec.source, StringName(spec.clip), skeleton, BONE_PREFIX);
		if (animation.is_null()) {
			continue;
		}
		animation->set_loop_mode(spec.loops ? Animation::LOOP_LINEAR : Animation::LOOP_NONE);
		library->add_animation(spec.logical, animation);
	}
	anim_player->add_animation_library("zombie", library);
}

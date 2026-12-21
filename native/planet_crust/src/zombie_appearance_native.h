#pragma once

// Native port of systems/enemies/zombie_appearance.gd: zombies are generated humans (HumanAvatar, still GDScript) with undead skin and the UAL zombie clips.

#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>

#include <vector>

namespace godot {

class ZombieAppearance : public RefCounted {
	GDCLASS(ZombieAppearance, RefCounted)

public:
	static constexpr int VARIANTS = 3;

protected:
	static void _bind_methods();

public:
	static Node3D *create(int p_seed_value = 0);
	static void prewarm_async();
	static bool ready();
	static void prewarm();
	static Dictionary clip_map();
	static Node3D *build_variant(int p_seed_value);

	static void _build_all_variants();
	static Dictionary _hair_for(const String &p_gender, const Ref<RandomNumberGenerator> &p_rng);
	static void _make_undead(Node3D *p_avatar, const Ref<RandomNumberGenerator> &p_rng);
	static void _attach_clips(Node3D *p_avatar);
};

} // namespace godot

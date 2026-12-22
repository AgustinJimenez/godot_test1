#pragma once

// What the parts of character_creator_native.cpp share.

#include "character_creator_native.h"

#include "outfit_fit_view_native.h"

#include <godot_cpp/classes/base_material3d.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/method_tweener.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace godot;

enum { SLOT_HAIR, SLOT_BEARD, SLOT_BROWS };

namespace character_creator_shared {

#define FEMALE_DIR "res://assets/models/imported_characters/402453fc-7d0e-4139-9cb0-f2dbe6276161/"
#define MALE_DIR "res://assets/models/imported_characters/8bcc06df-6c6e-42f0-b2c1-5f37ccf2b28b/"
#define HAIR_DIR "res://assets/models/universal_base_characters/hairstyles/"
#define OUTFIT_DIR "res://assets/models/modular_outfits_fantasy/"

struct Named {
	const char *id;
	const char *label;
};
struct Body {
	const char *kind_id;
	const char *label;
	const char *dir;
	const char *model_path;
	const char *mesh_name;
	const char *base_texture;
	const char *peasant;
	const char *ranger;
};
struct Tone {
	const char *id;
	const char *label;
	float r, g, b;
};
struct Part {
	const char *id;
	const char *label;
	const char *path;
	const char *only_body; // nullptr: every body
};

// Both bodies come from the "Universal Base Characters" pack, with a hand built humanoid_map in their catalog manifests.
inline const Body BODIES[] = {
	{ "custom_superhero_female_fullbody", "Female", FEMALE_DIR, FEMALE_DIR "Superhero_Female_FullBody.gltf", "Superhero_Female", FEMALE_DIR "T_Superhero_Female_Light_BaseColor.png",
			OUTFIT_DIR "Female_Peasant.gltf", OUTFIT_DIR "Female_Ranger.gltf" },
	{ "custom_superhero_male_fullbody", "Male", MALE_DIR, MALE_DIR "Superhero_Male_FullBody.gltf", "SuperHero_Male", MALE_DIR "T_Superhero_Male_Light_BaseColor.png",
			OUTFIT_DIR "Male_Peasant.gltf", OUTFIT_DIR "Male_Ranger.gltf" },
};

// The pack has no light or dark skin art: tones tint the one base texture, and a multiply tint can only darken, so "Tan" (no tint) is the lightest.
inline const Tone SKIN_TONES[] = { { "tan", "Tan", 1.0f, 1.0f, 1.0f }, { "caramel", "Caramel", 0.82f, 0.68f, 0.56f }, { "brown", "Brown", 0.62f, 0.48f, 0.38f }, { "deep", "Deep", 0.42f, 0.31f, 0.24f } };

// Real texture variants (T_Eye_<Label>.png next to each body), made once by recolouring the iris of the shipped brown eye texture.
inline const Named EYE_COLORS[] = { { "brown", "Brown" }, { "blue", "Blue" }, { "green", "Green" }, { "gray", "Gray" }, { "hazel", "Hazel" } };

// (Hair_Buns and Hair_BuzzedFemale are left out: their files bake vertices in another scale and axis convention and do not place with the same offset)
inline const Part HAIRSTYLES[] = { { "none", "None", "", nullptr }, { "long", "Long", HAIR_DIR "Hair_Long.gltf", nullptr }, { "simple_parted", "Simple Parted", HAIR_DIR "Hair_SimpleParted.gltf", nullptr },
	{ "buzzed", "Buzzed", HAIR_DIR "Hair_Buzzed.gltf", nullptr } };
inline const Part FACIAL_HAIR[] = { { "none", "None", "", nullptr }, { "beard", "Beard", HAIR_DIR "Hair_Beard.gltf", "custom_superhero_male_fullbody" } };
// (no "None": the skin texture already bakes eyebrows in, so it would look like Regular)
inline const Part EYEBROWS[] = { { "eyebrows_regular", "Regular", HAIR_DIR "Eyebrows_Regular.gltf", nullptr }, { "eyebrows_female", "Female", HAIR_DIR "Eyebrows_Female.gltf", "custom_superhero_female_fullbody" } };

// The hair meshes share a near white texture made for tinting, so this palette reaches real blonde and gray. It applies to all three parts.
inline const Tone HAIR_COLORS[] = { { "black", "Black", 0.05f, 0.045f, 0.045f }, { "dark_brown", "Dark Brown", 0.22f, 0.14f, 0.09f }, { "brown", "Brown", 0.4f, 0.26f, 0.15f },
	{ "blonde", "Blonde", 0.82f, 0.68f, 0.42f }, { "auburn", "Auburn", 0.45f, 0.16f, 0.09f }, { "gray", "Gray", 0.75f, 0.75f, 0.75f } };

inline const Part *parts_of(int p_kind, int64_t &r_count) {
	switch (p_kind) {
		case SLOT_HAIR:
			r_count = 4;
			return HAIRSTYLES;
		case SLOT_BEARD:
			r_count = 2;
			return FACIAL_HAIR;
		default:
			r_count = 2;
			return EYEBROWS;
	}
}

} // namespace character_creator_shared

using namespace character_creator_shared;

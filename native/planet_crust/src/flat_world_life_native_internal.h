#pragma once

// What the parts of flat_world_life_native.cpp share.

#include "flat_world_native.h"

#include "climb_props_native.h"
#include "flora_meshes_native.h"
#include "plant_species_native.h"
#include "player_native.h"
#include "species_registry_native.h"

#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/box_shape3d.hpp>
#include <godot_cpp/classes/cylinder_shape3d.hpp>
#include <godot_cpp/classes/gradient.hpp>
#include <godot_cpp/classes/gradient_texture1_d.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/multi_mesh_instance3d.hpp>
#include <godot_cpp/classes/particle_process_material.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/sky.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace flat_world_life_shared {

inline const double kTau = 6.283185307179586476925286766559;
inline const double kPi = 3.1415926535897932384626433832795;

inline Ref<RandomNumberGenerator> make_rng(uint64_t p_seed) {
	Ref<RandomNumberGenerator> rng;
	rng.instantiate();
	rng->set_seed(p_seed);
	return rng;
}

inline double ss(double p_from, double p_to, double p_x) {
	return Math::smoothstep(p_from, p_to, p_x);
}

} // namespace flat_world_life_shared

using namespace flat_world_life_shared;

#pragma once

// What the parts of flat_world_native.cpp share.

#include "flat_world_native.h"

#include "flora_meshes_native.h"
#include "plant_species_native.h"
#include "species_registry_native.h"

#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/height_map_shape3d.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/worker_thread_pool.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace flat_world_shared {

inline const double kTau = 6.283185307179586476925286766559;

} // namespace flat_world_shared

using namespace flat_world_shared;

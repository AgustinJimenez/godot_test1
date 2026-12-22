#pragma once

// What the parts of human_avatar_native.cpp share.

#include "human_avatar_native.h"

#include "arm_clearance_native.h"
#include "character_store_native.h"
#include "cloth_setup_native.h"
#include "human_brows_native.h"
#include "human_eyes_native.h"
#include "knee_corrective_native.h"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/geometry_instance3d.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/worker_thread_pool.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <unordered_map>
#include <vector>

using namespace godot;

namespace human_avatar_shared {
inline const char *const HEAD_BONE = "mixamorig_Head";

inline bool g_build_without_head_hair = false;

} // namespace human_avatar_shared

using namespace human_avatar_shared;

#pragma once

// What the parts of outfit_fit_editor_native.cpp share.

#include "outfit_fit_editor_native.h"

#include "outfit_fit_math_native.h"
#include "outfit_fit_solver_native.h"
#include "outfit_fit_view_native.h"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_magnify_gesture.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/scene_tree_timer.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/skin.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/tween.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace godot;

namespace outfit_fit_editor_shared {

inline const char *PROFILE_DIR = "res://assets/outfit_fit_profiles";
inline const int PROFILE_SCHEMA = 1;
inline const double DEFAULT_RADIUS = 0.08;
inline const double BODY_GRID_CELL_SIZE = 0.08;
inline const double AUTO_SEARCH_RADIUS = 0.45;

inline String handle_key(const String &p_mesh_key, int64_t p_surface, int64_t p_vertex) {
	return p_mesh_key + String("::") + String::num_int64(p_surface) + String("::") + String::num_int64(p_vertex);
}

inline Dictionary default_edit() {
	Dictionary edit;
	edit["offset"] = Vector3();
	edit["radius"] = DEFAULT_RADIUS;
	return edit;
}

} // namespace outfit_fit_editor_shared

using namespace outfit_fit_editor_shared;

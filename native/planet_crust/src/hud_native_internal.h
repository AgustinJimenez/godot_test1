#pragma once

// What the parts of hud_native.cpp share.

#include "hud_native.h"
#include "character_catalog_native.h"

#include "foot_ik_recorder_native.h"
#include "perf_probe_native.h"
#include "player_body_native.h"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/interval_tweener.hpp>
#include <godot_cpp/classes/property_tweener.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/margin_container.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/performance.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/text_server.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

#define BIND_M(NAME, ...) ClassDB::bind_method(D_METHOD(#NAME, ##__VA_ARGS__), &Hud::NAME);

namespace hud_shared {

inline int roundi(double p_value) {
	return (int)std::lround(p_value);
}

} // namespace hud_shared

using namespace hud_shared;

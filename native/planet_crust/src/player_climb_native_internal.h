#pragma once

// What the parts of player_climb_native.cpp share.

#include "player_climb_native.h"
#include "gvhmr_pack_native.h"
#include "climb_clips_native.h"
#include "climb_faces_native.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/class_db_singleton.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <vector>
#include <cmath>

using namespace godot;

#define SN(x) StringName(x)
// clip names of ClimbClips (the script's constants)
#define CLIP_IDLE StringName("climb_hang_idle")
#define CLIP_GRAB StringName("climb_hang_grab")
#define CLIP_UP StringName("climb_up")
#define CLIP_DOWN StringName("climb_down")
#define CLIP_BRACED StringName("climb_stand_grab")

// ---------------------------------------------------------------- the values the core keeps

#define CORE_CALL(R, N) \
	Object *c = core; \
	if (!c) { \
		return R; \
	}

namespace player_climb_shared {
inline double smooth(double a, double b, double x) {
	if (a == b) {
		return x < a ? 0.0 : 1.0;
	}
	const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
	return t * t * (3.0 - 2.0 * t);
}
inline double toward(double from, double to, double delta) {
	return std::abs(to - from) <= delta ? to : from + (to > from ? delta : -delta);
}
inline double clampd(double v, double a, double b) {
	return std::clamp(v, a, b);
}
inline Input *inp() {
	return Input::get_singleton();
}
inline StringName S_jump() {
	return StringName("jump");
}
inline StringName S_crouch() {
	return StringName("crouch");
}

} // namespace player_climb_shared

using namespace player_climb_shared;

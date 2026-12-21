#pragma once

// Three player satellites in native code (they were GDScript): PlayerIdleVariation (the standing idle made of baked one-breath clips), PlayerMotionMatching (the opt-in pose search for ground
// locomotion, PLAYER_MOTION_MATCHING=1) and PlayerMMModifier (the skeleton modifier that lays the pose search's pose over the animation's). The pose-search controller itself and the GVHMR
// pack stay GDScript objects called by name.

#include "idle_variation_native.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/skeleton_modifier3d.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/vector2.hpp>

namespace godot {

class PlayerBody;

class PlayerIdleVariation : public RefCounted {
	GDCLASS(PlayerIdleVariation, RefCounted)

	bool ready = false; // the clips and their variants are in the library
	Ref<IdleVariationNative> _scheduler;
	Ref<AnimationLibrary> _library;
	StringName _clip;
	int _take = 0;
	double _last_position = 0.0;
	double _rate = 1.0;

	void _add(const Ref<AnimationLibrary> &p_library, const StringName &p_base, const String &p_suffix, const Ref<Animation> &p_clip);
	static bool _is_idle(const StringName &p_clip);

protected:
	static void _bind_methods();

public:
	bool get_ready() const { return ready; }
	bool setup(const Ref<AnimationLibrary> &p_library, Skeleton3D *p_skeleton, const Dictionary &p_roles, int p_seed = 0);
	void restart();
	Dictionary step(const StringName &p_playing, double p_position);
};

class PlayerMMModifier : public SkeletonModifier3D {
	GDCLASS(PlayerMMModifier, SkeletonModifier3D)

	uint64_t _matcher_id = 0;
	double target = 0.0;
	double weight = 0.0;
	double ramp_time = 0.18;
	PackedInt32Array only_bones; // empty: the whole body; else only these bones

protected:
	static void _bind_methods();

public:
	Object *get_matcher() const;
	void set_matcher(Object *p_value);
	double get_target() const { return target; }
	void set_target(double p_value) { target = p_value; }
	double get_weight() const { return weight; }
	void set_weight(double p_value) { weight = p_value; }
	double get_ramp_time() const { return ramp_time; }
	void set_ramp_time(double p_value) { ramp_time = p_value; }
	PackedInt32Array get_only_bones() const { return only_bones; }
	void set_only_bones(const PackedInt32Array &p_value) { only_bones = p_value; }
	void _process_modification_with_delta(double p_delta) override;
};

class PlayerMotionMatching : public RefCounted {
	GDCLASS(PlayerMotionMatching, RefCounted)

	Variant _controller;
	uint64_t _body_id = 0;
	bool _active = false;
	bool enabled = false;
	bool _log = false;
	uint64_t _modifier_id = 0;
	PackedInt32Array _lower;

	void _ensure_modifier();
	PackedInt32Array _lower_body();

protected:
	static void _bind_methods();

public:
	static bool wanted();
	bool get_enabled() const { return enabled; }
	void setup(Object *p_body, const Dictionary &p_humanoid_map);
	bool drive(bool p_crouched, bool p_sprinting, const Vector2 &p_movement_input, bool p_armed, double p_delta);
	void _release();
};

} // namespace godot

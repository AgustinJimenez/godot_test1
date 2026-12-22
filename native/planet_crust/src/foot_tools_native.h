#pragma once

// The foot placement measurement and smoothing helpers that were tools/foot_ik/*.gd, and tools/outfit_pipeline/body_region_mask.gd.

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/typed_array.hpp>

namespace godot {

#define FOOT_FIELD(TYPE, NAME, DEFAULT)                   \
	TYPE NAME = DEFAULT;                                    \
	TYPE get_##NAME() const { return NAME; }                \
	void set_##NAME(const TYPE &p_value) { NAME = p_value; }

// What FootClearanceEvaluator measured.
class FootClearanceResult : public RefCounted {
	GDCLASS(FootClearanceResult, RefCounted)

protected:
	static void _bind_methods();

public:
	FOOT_FIELD(bool, available, false)
	FOOT_FIELD(String, reason, "unmeasured")
	FOOT_FIELD(int64_t, sample_count, 0)
	FOOT_FIELD(int64_t, penetrating_points, 0)
	FOOT_FIELD(int64_t, outside_footprint_points, 0)
	FOOT_FIELD(int64_t, boundary_points, 0)
	FOOT_FIELD(double, min_top_clearance_m, INFINITY)
	FOOT_FIELD(double, max_penetration_m, 0.0)
	FOOT_FIELD(int64_t, worst_point_index, -1)
	FOOT_FIELD(Vector3, surface_normal, Vector3())
	// Exit for the single deepest point, NOT a feasible whole-foot pose correction.
	FOOT_FIELD(Vector3, deepest_point_exit, Vector3())
	FOOT_FIELD(PackedFloat32Array, point_depths_m, PackedFloat32Array())
	FOOT_FIELD(PackedByteArray, point_boundary, PackedByteArray())
};

// Measurement only: final world-space foot samples against one finite box collider (orthogonal scaled boxes). No state, raycasts or bone writes.
class FootClearanceEvaluator : public RefCounted {
	GDCLASS(FootClearanceEvaluator, RefCounted)

protected:
	static void _bind_methods();

public:
	static Ref<FootClearanceResult> evaluate_box(const PackedVector3Array &p_points, const Transform3D &p_box, const Vector3 &p_size, double p_tolerance = 0.001);
};

// Immutable-after-build sparse skin samples. Rebuild when geometry, bindings or selected vertices change; poses are world-space skin matrices.
class FootClearanceSkinSamples : public RefCounted {
	GDCLASS(FootClearanceSkinSamples, RefCounted)

	PackedVector3Array vertices;
	PackedInt32Array offsets;
	PackedInt32Array binds;
	PackedFloat32Array weights;

protected:
	static void _bind_methods();

public:
	FootClearanceSkinSamples() { offsets.push_back(0); }
	bool append_surface(const PackedVector3Array &p_vertices, const PackedInt32Array &p_bones, const PackedFloat32Array &p_weights, const PackedInt32Array &p_selected);
	PackedVector3Array sample(const TypedArray<Transform3D> &p_transforms, const Transform3D &p_fallback) const;
};

// Live foot / geometry penetration check for a debug overlay: the worst box penetration of a set of world points.
class FootIkLivePenetrationMonitor : public RefCounted {
	GDCLASS(FootIkLivePenetrationMonitor, RefCounted)

protected:
	static void _bind_methods();

public:
	static Dictionary check(PhysicsDirectSpaceState3D *p_space, const PackedVector3Array &p_points, int64_t p_mask);
};

// A small idle-reposition step arc: a sine hump over an otherwise straight move, held short of geometry directly above.
class FootStepArc : public RefCounted {
	GDCLASS(FootStepArc, RefCounted)

	Dictionary state; // side -> {origin, target}

protected:
	static void _bind_methods();

public:
	void reset() { state.clear(); }
	void reset_side(const StringName &p_side) { state.erase(p_side); }
	double lift(PhysicsDirectSpaceState3D *p_space, const StringName &p_side, const Vector3 &p_position, const Vector3 &p_target, double p_peak, int64_t p_mask, const Array &p_exclude);
};

// Single-height horizontal target-path hold. Not a swept-foot-volume clearance check.
class FootTargetMotion : public RefCounted {
	GDCLASS(FootTargetMotion, RefCounted)

protected:
	static void _bind_methods();

public:
	static Vector3 hold_short_of_collision(PhysicsDirectSpaceState3D *p_space, const Vector3 &p_previous, const Vector3 &p_intended, int64_t p_mask, const Array &p_exclude);
};

// Consecutive-frame confirmation that a foot's raw contact has moved onto a genuinely higher surface, the SAME candidate across the whole streak.
class LandingUpperConfirmTracker : public RefCounted {
	GDCLASS(LandingUpperConfirmTracker, RefCounted)

	Dictionary frames, candidates; // side -> int, side -> Vector3

protected:
	static void _bind_methods();

public:
	void reset();
	void reset_side(const StringName &p_side);
	bool confirm(const StringName &p_side, const Vector3 &p_surface, int64_t p_hold_frames);
};

// A body mesh without the triangles an outfit covers (those whose vertices' strongest bone is a hidden one).
class BodyRegionMask : public RefCounted {
	GDCLASS(BodyRegionMask, RefCounted)

protected:
	static void _bind_methods();

public:
	static Ref<ArrayMesh> apply(MeshInstance3D *p_body, Node3D *p_outfit);
	static bool outfit_supplies_hand_bridge(Node3D *p_outfit);
};

#undef FOOT_FIELD

} // namespace godot

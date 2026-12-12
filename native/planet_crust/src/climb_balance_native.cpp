#include "climb_balance_native.h"

#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/core/class_db.hpp>

#include <cmath>

using namespace godot;

namespace {

struct Cast {
	PhysicsDirectSpaceState3D *space = nullptr;
	Ref<PhysicsRayQueryParameters3D> query;

	Cast(const Ref<World3D> &p_world, int64_t p_mask, const TypedArray<RID> &p_exclude) {
		if (p_world.is_valid()) {
			space = p_world->get_direct_space_state();
		}
		query.instantiate();
		query->set_collision_mask((uint32_t)p_mask);
		query->set_exclude(p_exclude);
	}

	// true when something is hit going down from `p_from` by `p_down` m
	bool ground(const Vector3 &p_from, double p_down) {
		if (space == nullptr) {
			return true; // no space: nothing is read as a void
		}
		query->set_from(p_from);
		query->set_to(p_from - Vector3(0, 1, 0) * (real_t)p_down);
		return !space->intersect_ray(query).is_empty();
	}
};

Vector3 flat_unit(const Vector3 &p_axis) {
	Vector3 flat(p_axis.x, 0.0, p_axis.z);
	return flat.length() > 1e-6 ? flat.normalized() : Vector3();
}

// ground under the feet but none to either side along `p_flat`
bool void_both_sides(Cast &p_cast, const Vector3 &p_feet, const Vector3 &p_flat, double p_side_probe, double p_void_depth) {
	if (p_flat == Vector3()) {
		return false;
	}
	for (int s = 0; s < 2; s++) {
		double side = s == 0 ? -1.0 : 1.0;
		Vector3 from = p_feet + p_flat * (real_t)(side * p_side_probe) + Vector3(0, 1, 0) * (real_t)0.3;
		if (p_cast.ground(from, 0.3 + p_void_depth)) {
			return false;
		}
	}
	return true;
}

} // namespace

void ClimbBalanceNative::_bind_methods() {
	ClassDB::bind_static_method("ClimbBalanceNative", D_METHOD("is_narrow", "world", "feet", "axis_x", "axis_z", "side_probe", "void_depth", "mask", "exclude"), &ClimbBalanceNative::is_narrow);
	ClassDB::bind_static_method("ClimbBalanceNative", D_METHOD("pushing_off", "world", "feet", "axis_x", "axis_z", "wish", "side_probe", "void_depth", "edge_probe", "mask", "exclude"), &ClimbBalanceNative::pushing_off);
	ClassDB::bind_static_method("ClimbBalanceNative", D_METHOD("arms", "feet", "right", "forward", "spread", "height", "ahead", "wobble", "phase"), &ClimbBalanceNative::arms);
}

bool ClimbBalanceNative::is_narrow(const Ref<World3D> &p_world, const Vector3 &p_feet, const Vector3 &p_axis_x, const Vector3 &p_axis_z, double p_side_probe, double p_void_depth, int64_t p_mask, const TypedArray<RID> &p_exclude) {
	Cast cast(p_world, p_mask, p_exclude);
	return void_both_sides(cast, p_feet, flat_unit(p_axis_x), p_side_probe, p_void_depth) || void_both_sides(cast, p_feet, flat_unit(p_axis_z), p_side_probe, p_void_depth);
}

bool ClimbBalanceNative::pushing_off(const Ref<World3D> &p_world, const Vector3 &p_feet, const Vector3 &p_axis_x, const Vector3 &p_axis_z, const Vector3 &p_wish, double p_side_probe, double p_void_depth, double p_edge_probe, int64_t p_mask, const TypedArray<RID> &p_exclude) {
	Cast cast(p_world, p_mask, p_exclude);
	Vector3 axes[2] = { flat_unit(p_axis_x), flat_unit(p_axis_z) };
	for (const Vector3 &flat : axes) {
		if (!void_both_sides(cast, p_feet, flat, p_side_probe, p_void_depth)) {
			continue;
		}
		for (int s = 0; s < 2; s++) {
			double side = s == 0 ? -1.0 : 1.0;
			if ((double)p_wish.dot(flat * (real_t)side) < 0.4) {
				continue;
			}
			Vector3 from = p_feet + flat * (real_t)(side * p_edge_probe) + Vector3(0, 1, 0) * (real_t)0.3;
			if (!cast.ground(from, 0.3 + p_void_depth)) {
				return true;
			}
		}
	}
	return false;
}

Dictionary ClimbBalanceNative::arms(const Vector3 &p_feet, const Vector3 &p_right, const Vector3 &p_forward, double p_spread, double p_height, double p_ahead, double p_wobble, double p_phase) {
	double flail = p_wobble * std::sin(p_phase);
	Vector3 up(0, 1, 0);
	Vector3 spread = p_right * (real_t)(p_spread * (1.0 + 0.25 * p_wobble));
	Vector3 ahead = p_forward * (real_t)p_ahead;
	Vector3 base = p_feet + up * (real_t)p_height + ahead;
	Dictionary r;
	r["left"] = base - spread + up * (real_t)(0.35 * flail) + p_forward * (real_t)(0.3 * flail);
	r["right"] = base + spread - up * (real_t)(0.35 * flail) - p_forward * (real_t)(0.3 * flail);
	return r;
}

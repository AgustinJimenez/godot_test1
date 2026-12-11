#pragma once

// The climb's edge finder in native code (task 109): ClimbProbeNative is actors/player/climb/climb_probe.gd, ray casts only. ClimbProbe (the script) calls it when the library
// is loaded and keeps its own GDScript code as the fallback, with the same numbers. A ledge is {point, normal, top}.

#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/typed_array.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector3.hpp>

namespace godot {

class ClimbProbeNative : public RefCounted {
	GDCLASS(ClimbProbeNative, RefCounted)

protected:
	static void _bind_methods();

public:
	static Dictionary find(const Ref<World3D> &p_world, const Vector3 &p_feet, const Vector3 &p_forward, int64_t p_mask, const TypedArray<RID> &p_exclude);
	static Dictionary follow(const Ref<World3D> &p_world, const Dictionary &p_ledge, const Vector3 &p_point, int64_t p_mask, const TypedArray<RID> &p_exclude);
	static Dictionary find_below(const Ref<World3D> &p_world, const Vector3 &p_feet, const Vector3 &p_forward, int64_t p_mask, const TypedArray<RID> &p_exclude);
	static bool ground_within(const Ref<World3D> &p_world, const Vector3 &p_at, double p_distance, int64_t p_mask, const TypedArray<RID> &p_exclude);
	static Dictionary find_cover(const Ref<World3D> &p_world, const Vector3 &p_at, const Vector3 &p_toward, int64_t p_mask, const TypedArray<RID> &p_exclude);
	static Dictionary find_pole(const Ref<World3D> &p_world, const Vector3 &p_at, const Vector3 &p_forward, int64_t p_mask, const TypedArray<RID> &p_exclude);
	static Dictionary find_run_wall(const Ref<World3D> &p_world, const Vector3 &p_at, const Vector3 &p_forward, int64_t p_mask, const TypedArray<RID> &p_exclude);
	static Dictionary find_vault(const Ref<World3D> &p_world, const Vector3 &p_feet, const Vector3 &p_forward, int64_t p_mask, const TypedArray<RID> &p_exclude);
	static Dictionary find_corner(const Ref<World3D> &p_world, const Dictionary &p_ledge, int64_t p_side, int64_t p_mask, const TypedArray<RID> &p_exclude);
	static Dictionary find_next(const Ref<World3D> &p_world, const Dictionary &p_ledge, const Vector2 &p_direction, int64_t p_mask, const TypedArray<RID> &p_exclude, double p_reach_scale = 1.0);
};

} // namespace godot

// ClimbProbe: the climb's ledge search under the name the labs know, static methods over the native search (climb_probe_native.cpp).

#include "climb_probe_native.h"

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/core/class_db.hpp>

using namespace godot;

namespace godot {

class ClimbProbe : public RefCounted {
	GDCLASS(ClimbProbe, RefCounted)

protected:
	static void _bind_methods();

public:
	static Dictionary find(Object *p_world, const Vector3 &p_feet, const Vector3 &p_forward, int64_t p_mask, const Array &p_exclude);
	static Dictionary find_next(Object *p_world, const Dictionary &p_ledge, const Vector2 &p_direction, int64_t p_mask, const Array &p_exclude, double p_reach_scale = 1.0);
};

} // namespace godot

static Object *probe_core() {
	static Ref<RefCounted> *core = memnew(Ref<RefCounted>); // (leaked on purpose: a static Ref would release after the engine is gone)
	if (core->is_null()) {
		*core = ClassDB::instantiate("ClimbProbeNative");
	}
	return core->ptr();
}

Dictionary ClimbProbe::find(Object *p_world, const Vector3 &p_feet, const Vector3 &p_forward, int64_t p_mask, const Array &p_exclude) {
	Variant r = probe_core()->call("find", p_world, p_feet, p_forward, p_mask, p_exclude);
	return r.get_type() == Variant::DICTIONARY ? Dictionary(r) : Dictionary();
}

Dictionary ClimbProbe::find_next(Object *p_world, const Dictionary &p_ledge, const Vector2 &p_direction, int64_t p_mask, const Array &p_exclude, double p_reach_scale) {
	if (p_direction.length_squared() < 0.01) {
		return Dictionary();
	}
	Variant r = probe_core()->call("find_next", p_world, p_ledge, p_direction, p_mask, p_exclude, p_reach_scale);
	return r.get_type() == Variant::DICTIONARY ? Dictionary(r) : Dictionary();
}

void ClimbProbe::_bind_methods() {
	ClassDB::bind_static_method("ClimbProbe", D_METHOD("find", "world", "feet", "forward", "mask", "exclude"), &ClimbProbe::find);
	ClassDB::bind_static_method("ClimbProbe", D_METHOD("find_next", "world", "ledge", "direction", "mask", "exclude", "reach_scale"), &ClimbProbe::find_next, DEFVAL(1.0));
}

void register_climb_probe_face() {
	GDREGISTER_CLASS(ClimbProbe);
}

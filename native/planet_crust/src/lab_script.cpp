// The waiting of the native labs (see lab_script.h).
#include "lab_script.h"

#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>

using namespace godot;

void LabWaker::_bind_methods() {
	MethodInfo info;
	info.name = "wake";
	ClassDB::bind_vararg_method(METHOD_FLAGS_DEFAULT, "wake", &LabWaker::wake, info);
}

Variant LabWaker::wake(const Variant **p_args, GDExtensionInt p_count, GDExtensionCallError &r_error) {
	r_error.error = GDEXTENSION_CALL_OK;
	if (waiting) {
		answer = p_count > 0 ? *p_args[0] : Variant();
		const Ref<LabWaker> alive(this); // (the task lets go of this as soon as it goes on)
		std::exchange(waiting, nullptr).resume();
	}
	return Variant();
}

void LabSignal::await_suspend(std::coroutine_handle<> p_waiting) {
	waker.instantiate();
	waker->waiting = p_waiting;
	signal.connect(Callable(waker.ptr(), "wake"), Object::CONNECT_ONE_SHOT);
}

LabTask godot::lab_physics_frames(const Node *p_node, int p_count) {
	for (int i = 0; i < p_count; i++) {
		co_await lab_physics_frame(p_node);
	}
}

LabTask godot::lab_process_frames(const Node *p_node, int p_count) {
	for (int i = 0; i < p_count; i++) {
		co_await lab_process_frame(p_node);
	}
}

LabTask godot::lab_seconds(const Node *p_node, double p_seconds) {
	const Ref<SceneTreeTimer> timer = p_node->get_tree()->create_timer(p_seconds);
	co_await LabSignal(timer.ptr(), "timeout");
}

Quaternion godot::lab_turn_to(const Vector3 &p_from, const Vector3 &p_to) {
	const Vector3 from = p_from.normalized(), to = p_to.normalized();
	const double half = 1.0 + from.dot(to);
	if (half < 1e-6) {
		return Quaternion(Math::abs(from.x) < 0.9 ? from.cross(Vector3(1, 0, 0)).normalized() : from.cross(Vector3(0, 1, 0)).normalized(), Math_PI);
	}
	const Vector3 axis = from.cross(to);
	return Quaternion(axis.x, axis.y, axis.z, half).normalized();
}

double godot::lab_degrees_between(const Quaternion &p_a, const Quaternion &p_b) {
	const double d = p_a.dot(p_b);
	return Math::rad_to_deg(Math::acos(CLAMP(d * d * 2.0 - 1.0, -1.0, 1.0)));
}

String godot::lab_argument(const String &p_name, const String &p_default) {
	const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
	const String start = p_name + String("=");
	String found = p_default;
	for (int i = 0; i < args.size(); i++) {
		if (args[i].begins_with(start)) {
			found = args[i].substr(start.length());
		}
	}
	return found;
}

bool godot::lab_flag(const String &p_name) {
	return OS::get_singleton()->get_cmdline_user_args().has(p_name);
}

LabOptions::LabOptions() {
	const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
	for (int i = 0; i < args.size(); i++) {
		const int at = args[i].find("=");
		if (at >= 0) {
			values[args[i].substr(0, at)] = args[i].substr(at + 1); // (a value may hold a "=" itself)
		}
	}
}

namespace {
class FunctionCallable : public CallableCustom {
	ObjectID owner;
	std::function<void(const Variant &)> function;

	static bool same(const CallableCustom *p_a, const CallableCustom *p_b) { return p_a == p_b; }
	static bool before(const CallableCustom *p_a, const CallableCustom *p_b) { return p_a < p_b; }

public:
	FunctionCallable(Object *p_owner, std::function<void(const Variant &)> p_function) :
			owner(p_owner->get_instance_id()), function(std::move(p_function)) {}

	uint32_t hash() const override { return (uint32_t)((uintptr_t)this >> 4); }
	String get_as_text() const override { return "lab function"; }
	CompareEqualFunc get_compare_equal_func() const override { return same; }
	CompareLessFunc get_compare_less_func() const override { return before; }
	ObjectID get_object() const override { return owner; }
	void call(const Variant **p_arguments, int p_count, Variant &r_value, GDExtensionCallError &r_error) const override {
		r_error.error = GDEXTENSION_CALL_OK;
		function(p_count > 0 ? *p_arguments[0] : Variant());
	}
};
} // namespace

Callable godot::lab_call(Object *p_owner, std::function<void(const Variant &)> p_function) {
	return Callable(memnew(FunctionCallable(p_owner, std::move(p_function))));
}

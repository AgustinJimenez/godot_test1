#pragma once

// GDScript's `await` for the native labs and checks (tests/manual): a method that returns LabTask can wait for frames, seconds and signals in the
// middle of its body, so a lab reads top to bottom like the script it was.
//
//   class MyCheck : public Node3D { LabTask task; LabTask play(); ... };
//   void MyCheck::_ready() { task = play(); }          // runs up to its first wait at once, as a script's call does
//   LabTask MyCheck::play() {
//       co_await lab_physics_frames(this, 20);
//       co_await walk(3.0);                             // another LabTask
//       const Ref<Image> image = co_await LabSignal(baker->bake("oak"));  // the signal's first argument
//       const double moved = co_await measure();        // a LabValue<double>
//   }
//
// Keep the outermost task in a member: when the node is freed the task goes with it, and nothing it was waiting for can wake it any more.
// Do not make a lambda with captures a coroutine (its captures die before it wakes): use a method.
// Coroutines are C++20; SConstruct builds the files that include this header with -std=gnu++20 and the rest as before.

#include <cmath>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/scene_tree_timer.hpp>
#include <godot_cpp/variant/signal.hpp>

#include <coroutine>
#include <functional>
#include <optional>
#include <utility>

namespace godot {

// Wakes a waiting task when the signal it is connected to is emitted. It belongs to the task's own frame, so it dies with it.
class LabWaker : public RefCounted {
	GDCLASS(LabWaker, RefCounted)

protected:
	static void _bind_methods();

public:
	std::coroutine_handle<> waiting;
	Variant answer;

	Variant wake(const Variant **p_args, GDExtensionInt p_count, GDExtensionCallError &r_error);
};

// `co_await LabSignal(signal)`: the next time it is emitted; gives its first argument.
class LabSignal {
	Signal signal;
	Ref<LabWaker> waker;

public:
	explicit LabSignal(const Signal &p_signal) :
			signal(p_signal) {}
	LabSignal(Object *p_object, const StringName &p_name) :
			signal(p_object, p_name) {}

	bool await_ready() const { return false; }
	void await_suspend(std::coroutine_handle<> p_waiting);
	Variant await_resume() { return waker->answer; }
};

template <typename T>
class LabValue;

struct LabPromiseBase {
	std::coroutine_handle<> caller; // who waits for this task

	struct Finish {
		bool await_ready() const noexcept { return false; }
		template <typename P>
		std::coroutine_handle<> await_suspend(std::coroutine_handle<P> p_done) noexcept {
			const std::coroutine_handle<> caller = p_done.promise().caller;
			return caller ? caller : std::noop_coroutine();
		}
		void await_resume() const noexcept {}
	};

	std::suspend_never initial_suspend() const noexcept { return {}; }
	Finish final_suspend() const noexcept { return {}; }
	void unhandled_exception() const noexcept {}
};

template <typename T>
struct LabPromise : LabPromiseBase {
	std::optional<T> value;
	LabValue<T> get_return_object();
	void return_value(T p_value) { value = std::move(p_value); }
	T take() { return std::move(*value); }
};

template <>
struct LabPromise<void> : LabPromiseBase {
	LabValue<void> get_return_object();
	void return_void() const noexcept {}
	void take() const {}
};

template <typename T>
class LabValue {
public:
	using promise_type = LabPromise<T>;
	using Handle = std::coroutine_handle<promise_type>;

private:
	Handle handle;

public:
	LabValue() = default;
	explicit LabValue(Handle p_handle) :
			handle(p_handle) {}
	LabValue(LabValue &&p_other) noexcept :
			handle(std::exchange(p_other.handle, nullptr)) {}
	LabValue &operator=(LabValue &&p_other) noexcept {
		if (this != &p_other) {
			stop();
			handle = std::exchange(p_other.handle, nullptr);
		}
		return *this;
	}
	LabValue(const LabValue &) = delete;
	LabValue &operator=(const LabValue &) = delete;
	~LabValue() { stop(); }

	// Forgets the task: whatever it was waiting for no longer wakes it.
	void stop() {
		if (handle) {
			std::exchange(handle, nullptr).destroy();
		}
	}
	bool running() const { return handle && !handle.done(); }

	bool await_ready() const { return !handle || handle.done(); }
	void await_suspend(std::coroutine_handle<> p_caller) { handle.promise().caller = p_caller; }
	T await_resume() { return handle.promise().take(); }
};

template <typename T>
LabValue<T> LabPromise<T>::get_return_object() {
	return LabValue<T>(std::coroutine_handle<LabPromise<T>>::from_promise(*this));
}
inline LabValue<void> LabPromise<void>::get_return_object() {
	return LabValue<void>(std::coroutine_handle<LabPromise<void>>::from_promise(*this));
}

using LabTask = LabValue<void>;

inline LabSignal lab_physics_frame(const Node *p_node) { return LabSignal(p_node->get_tree(), "physics_frame"); }
inline LabSignal lab_process_frame(const Node *p_node) { return LabSignal(p_node->get_tree(), "process_frame"); }
LabTask lab_physics_frames(const Node *p_node, int p_count);
LabTask lab_process_frames(const Node *p_node, int p_count);
LabTask lab_seconds(const Node *p_node, double p_seconds);

// The angle between two rotations, in degrees. (Not Quaternion::angle_to: godot-cpp's does not clamp the acos, and two equal rotations can give NaN.)
double lab_degrees_between(const Quaternion &p_a, const Quaternion &p_b);

// The shortest turn from one direction to another. (Not Quaternion(from, to): the single-precision godot-cpp's gives no turn at all under a quarter of a degree, 2 mm at the end of a leg.)
Quaternion lab_turn_to(const Vector3 &p_from, const Vector3 &p_to);

// The value of `--name=value` among the arguments after `--` (the last one given), or the default; and whether a bare flag is there.
String lab_argument(const String &p_name, const String &p_default = String());
bool lab_flag(const String &p_name);

// A Callable of a function, for a button or a slider: it is given the signal's first argument (nil when there is none). `p_owner` is the object whose end ends the connection.
Callable lab_call(Object *p_owner, std::function<void(const Variant &)> p_function);

// The `name=value` words after `--` (the animation tools take their options that way).
struct LabOptions {
	Dictionary values;

	LabOptions();
	bool has(const String &p_name) const { return values.has(p_name); }
	String text(const String &p_name, const String &p_default = String()) const { return values.get(p_name, p_default); }
	double number(const String &p_name, double p_default) const { return has(p_name) ? text(p_name).to_float() : p_default; }
	PackedStringArray list(const String &p_name) const { return text(p_name).split(",", false); }
};

} // namespace godot

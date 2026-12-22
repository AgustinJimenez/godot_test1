#pragma once

// A node held the way a script variable holds it: once it is freed, it reads as null instead of dangling.

#include <godot_cpp/core/object.hpp>

namespace godot {

template <class T>
class ObjectRef {
	uint64_t id = 0;

public:
	ObjectRef() = default;
	ObjectRef(T *p_object) { *this = p_object; }
	ObjectRef &operator=(T *p_object) {
		id = p_object != nullptr ? (uint64_t)p_object->get_instance_id() : 0;
		return *this;
	}
	T *get() const { return id == 0 ? nullptr : Object::cast_to<T>(ObjectDB::get_instance(id)); }
	operator T *() const { return get(); }
	T *operator->() const { return get(); }
};

} // namespace godot

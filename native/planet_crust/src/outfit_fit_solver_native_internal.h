#pragma once

// What the parts of outfit_fit_solver_native.cpp share.

#include "outfit_fit_solver_native.h"

#include "outfit_fit_math_native.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/base_material3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/aabb.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/quaternion.hpp>
#include <godot_cpp/variant/vector4.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <unordered_set>
#include <vector>

using namespace godot;

namespace outfit_fit_solver_shared {

typedef std::array<int64_t, 3> Key3;

inline MeshInstance3D *mesh_of(const Variant &p_value) {
	return p_value.get_type() == Variant::OBJECT ? Object::cast_to<MeshInstance3D>((Object *)p_value) : nullptr;
}

inline Dictionary surface_of(const Dictionary &p_mesh_states, const String &p_mesh_key, int64_t p_surface) {
	const Dictionary state = p_mesh_states.get(p_mesh_key, Dictionary());
	const Array surfaces = state.get("surfaces", Array());
	if (p_surface < 0 || p_surface >= surfaces.size()) {
		return Dictionary();
	}
	return surfaces[p_surface];
}

inline TypedArray<Dictionary> descriptors_of(const Dictionary &p_mesh_states) {
	TypedArray<Dictionary> result;
	const Array keys = p_mesh_states.keys();
	const String separator = String::chr(0x1f);
	for (int64_t k = 0; k < keys.size(); k++) {
		const String mesh_key = keys[k];
		const Dictionary state = p_mesh_states[keys[k]];
		MeshInstance3D *mesh = mesh_of(state["node"]);
		const Array surfaces = state["surfaces"];
		for (int64_t s = 0; s < surfaces.size(); s++) {
			const Dictionary surface = surfaces[s];
			if (!(bool)surface["is_clothing"]) {
				continue;
			}
			const Array components = surface["components"];
			for (int64_t c = 0; c < components.size(); c++) {
				const Dictionary component = components[c];
				Dictionary descriptor;
				descriptor["id"] = mesh_key + separator + String::num_int64(s) + separator + String::num_int64(c);
				descriptor["mesh_key"] = mesh_key;
				descriptor["surface_index"] = s;
				descriptor["component_index"] = c;
				descriptor["mesh_instance"] = mesh;
				descriptor["surface"] = surface;
				descriptor["indices"] = component["indices"];
				descriptor["vertex_indices"] = component["vertex_indices"];
				result.append(descriptor);
			}
		}
	}
	return result;
}

} // namespace outfit_fit_solver_shared

using namespace outfit_fit_solver_shared;

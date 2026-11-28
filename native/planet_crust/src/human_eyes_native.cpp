#include "human_eyes_native.h"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/string_name.hpp>

namespace godot {

namespace {

constexpr int SEGMENTS = 40;
constexpr int RINGS = 28;

// the ball grows / shrinks a little with the eye-size keys and is squashed sideways with the head width (a narrowed head squeezes the socket: the full-width ball
// poked through the cheek); measured in tools/blender/make_eyes.py's time
real_t key_scale(const String &p_key) {
	if (p_key == "eyes_small") {
		return 0.92;
	}
	if (p_key == "eyes_big") {
		return 1.1;
	}
	return 1.0;
}

real_t key_x_scale(const String &p_key) {
	if (p_key == "head_narrow") {
		return 0.8;
	}
	if (p_key == "head_wide") {
		return 1.1;
	}
	return 1.0;
}

Vector3 read_vector(const Variant &p_value) {
	const Array a = p_value;
	if (a.size() < 3) {
		return Vector3();
	}
	return Vector3(real_t(double(a[0])), real_t(double(a[1])), real_t(double(a[2])));
}

} // namespace

void HumanEyes::_bind_methods() {
	ClassDB::bind_static_method("HumanEyes", D_METHOD("build", "data"), &HumanEyes::build);
	ClassDB::bind_static_method("HumanEyes", D_METHOD("build_for", "gender"), &HumanEyes::build_for);
}

Ref<ArrayMesh> HumanEyes::build_for(const String &p_gender) {
	const String path = "res://assets/models/humans/" + p_gender.to_lower() + "_eye_shapes.json";
	if (!FileAccess::file_exists(path)) {
		return Ref<ArrayMesh>();
	}
	const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(path));
	if (parsed.get_type() != Variant::DICTIONARY) {
		return Ref<ArrayMesh>();
	}
	return build(parsed);
}

Ref<ArrayMesh> HumanEyes::build(const Dictionary &p_data) {
	Ref<ArrayMesh> mesh;
	if (!p_data.has("radius") || !p_data.has("left") || !p_data.has("right")) {
		return mesh;
	}
	const real_t radius = real_t(double(p_data["radius"]));
	if (radius <= 0.0) {
		return mesh;
	}
	const Vector3 centres[2] = { read_vector(p_data["left"]), read_vector(p_data["right"]) };

	// one sphere, poles along +-Y (the eye looks along +Z): a ring of SEGMENTS vertices for each of RINGS - 1 latitudes and the two poles
	const int per_eye = SEGMENTS * (RINGS - 1) + 2;
	PackedVector3Array vertices, normals;
	PackedVector2Array uvs;
	PackedInt32Array indices;
	vertices.resize(per_eye * 2);
	normals.resize(per_eye * 2);
	uvs.resize(per_eye * 2);
	for (int eye = 0; eye < 2; eye++) {
		const int base = eye * per_eye;
		for (int v = 0; v < per_eye; v++) {
			Vector3 n;
			if (v == per_eye - 2) {
				n = Vector3(0, 1, 0);
			} else if (v == per_eye - 1) {
				n = Vector3(0, -1, 0);
			} else {
				const int ring = v / SEGMENTS + 1; // 1 .. RINGS - 1, from the top pole down
				const int seg = v % SEGMENTS;
				const real_t polar = Math_PI * real_t(ring) / real_t(RINGS);
				const real_t azimuth = Math_TAU * real_t(seg) / real_t(SEGMENTS);
				n = Vector3(Math::sin(polar) * Math::cos(azimuth), Math::cos(polar), Math::sin(polar) * Math::sin(azimuth));
			}
			vertices.set(base + v, centres[eye] + n * radius);
			normals.set(base + v, n);
			uvs.set(base + v, Vector2(0.5 + Math::atan2(n.z, n.x) / Math_TAU, 0.5 - 0.5 * n.y));
		}
		const int top = base + per_eye - 2;
		const int bottom = base + per_eye - 1;
		auto at = [&](int ring, int seg) { return base + (ring - 1) * SEGMENTS + (seg % SEGMENTS); };
		for (int s = 0; s < SEGMENTS; s++) {
			// the fan at the top pole, then the quads between latitudes, then the fan at the bottom (clockwise seen from outside: Godot's front face)
			indices.push_back(top);
			indices.push_back(at(1, s));
			indices.push_back(at(1, s + 1));
		}
		for (int ring = 1; ring < RINGS - 1; ring++) {
			for (int s = 0; s < SEGMENTS; s++) {
				const int a = at(ring, s), b = at(ring, s + 1), c = at(ring + 1, s), d = at(ring + 1, s + 1);
				indices.push_back(a);
				indices.push_back(c);
				indices.push_back(b);
				indices.push_back(b);
				indices.push_back(c);
				indices.push_back(d);
			}
		}
		for (int s = 0; s < SEGMENTS; s++) {
			indices.push_back(bottom);
			indices.push_back(at(RINGS - 1, s + 1));
			indices.push_back(at(RINGS - 1, s));
		}
	}

	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_TEX_UV] = uvs;
	arrays[Mesh::ARRAY_INDEX] = indices;

	// a blend shape per body key: absolute positions (the normalized mode a glTF import uses)
	const Dictionary shapes = p_data.get("shapes", Dictionary());
	const Array keys = shapes.keys();
	Array blend_arrays;
	mesh.instantiate();
	for (int k = 0; k < keys.size(); k++) {
		const String key = keys[k];
		const Dictionary entry = shapes[key];
		const Vector3 moves[2] = { read_vector(entry.get("l", Array())), read_vector(entry.get("r", Array())) };
		const real_t scale = key_scale(key);
		const real_t x_scale = key_x_scale(key);
		PackedVector3Array moved;
		moved.resize(per_eye * 2);
		for (int eye = 0; eye < 2; eye++) {
			for (int v = 0; v < per_eye; v++) {
				Vector3 local = (vertices[eye * per_eye + v] - centres[eye]) * scale;
				local.x *= x_scale;
				moved.set(eye * per_eye + v, local + centres[eye] + moves[eye]);
			}
		}
		Array shape;
		shape.resize(Mesh::ARRAY_MAX);
		shape[Mesh::ARRAY_VERTEX] = moved;
		shape[Mesh::ARRAY_NORMAL] = normals;
		blend_arrays.push_back(shape);
		mesh->add_blend_shape(StringName(key));
	}
	mesh->set_blend_shape_mode(Mesh::BLEND_SHAPE_MODE_NORMALIZED);
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays, blend_arrays);
	return mesh;
}

} // namespace godot

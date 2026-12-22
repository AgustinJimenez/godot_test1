#include "human_lab_face_native.h"

#include "human_brows_native.h"
#include "human_hair_native.h"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>

#include <cmath>
#include <cstdio>

using namespace godot;

namespace {

String generated_style(const String &p_suffix) {
	if (p_suffix == "_mf") {
		return "thick_flat";
	}
	if (p_suffix == "_mf03") {
		return "thin_straight";
	}
	if (p_suffix == "_mf09") {
		return "medium_arched";
	}
	return "thick_arched";
}

String milliseconds_since(uint64_t p_started_us) {
	char buffer[32];
	snprintf(buffer, sizeof(buffer), "%.1f", (double)(Time::get_singleton()->get_ticks_usec() - p_started_us) / 1000.0);
	return String(buffer);
}

MeshInstance3D *grown(const Dictionary &p_built, const char *p_name) {
	MeshInstance3D *node = memnew(MeshInstance3D);
	node->set_name(p_name);
	node->set_mesh(HumanHair::make_mesh(p_built));
	return node;
}

} // namespace

void HumanLabFace::_bind_methods() {
	const StringName cls = "HumanLabFace";
	ClassDB::bind_static_method(cls, D_METHOD("face_baked", "source", "face_values"), &HumanLabFace::face_baked);
	ClassDB::bind_static_method(cls, D_METHOD("eye_centres", "eyes", "face_values"), &HumanLabFace::eye_centres);
	ClassDB::bind_static_method(cls, D_METHOD("brows", "body", "eyes", "face_values", "gender", "style_suffix", "height_mm", "thickness"), &HumanLabFace::brows);
	ClassDB::bind_static_method(cls, D_METHOD("lash_binds", "gender", "body"), &HumanLabFace::lash_binds);
	ClassDB::bind_static_method(cls, D_METHOD("lashes", "body", "eyes", "face_values", "binds", "length", "curl", "thickness"), &HumanLabFace::lashes);
}

Ref<ArrayMesh> HumanLabFace::face_baked(const Ref<ArrayMesh> &p_source, const Dictionary &p_face_values) {
	PackedStringArray names;
	PackedFloat32Array values;
	const Array keys = p_face_values.keys();
	for (int64_t i = 0; i < keys.size(); i++) {
		const double value = p_face_values[keys[i]];
		if (std::abs(value) > 0.0001) {
			names.push_back(String(keys[i]));
			values.push_back((float)value);
		}
	}
	return names.is_empty() ? p_source : HumanHair::bake_shapes(p_source, names, values);
}

PackedVector3Array HumanLabFace::eye_centres(const Ref<ArrayMesh> &p_eyes, const Dictionary &p_face_values) {
	const Ref<ArrayMesh> baked = face_baked(p_eyes, p_face_values);
	Vector3 plus;
	Vector3 minus;
	int64_t plus_count = 0;
	int64_t minus_count = 0;
	const PackedVector3Array vertices = baked->surface_get_arrays(0)[Mesh::ARRAY_VERTEX];
	for (int64_t i = 0; i < vertices.size(); i++) {
		const Vector3 point = vertices[i];
		if (point.x > 0.0f) {
			plus += point;
			plus_count++;
		} else {
			minus += point;
			minus_count++;
		}
	}
	PackedVector3Array out;
	if (plus_count > 0 && minus_count > 0) {
		out.push_back(plus / (real_t)plus_count);
		out.push_back(minus / (real_t)minus_count);
	}
	return out;
}

Dictionary HumanLabFace::brows(const Ref<ArrayMesh> &p_body, const Ref<ArrayMesh> &p_eyes, const Dictionary &p_face_values, const String &p_gender, const String &p_style_suffix, double p_height_mm, double p_thickness) {
	const PackedVector3Array eyes = eye_centres(p_eyes, p_face_values);
	if (eyes.size() < 2) {
		return Dictionary();
	}
	const uint64_t started = Time::get_singleton()->get_ticks_usec();
	Dictionary params = HumanBrows::default_params_for(p_gender);
	params["eyes"] = eyes;
	params["style"] = generated_style(p_style_suffix);
	params["height"] = p_height_mm;
	params["thickness"] = p_thickness;
	const Dictionary built = HumanBrows::build_arrays(HumanHair::prepare(face_baked(p_body, p_face_values)), params);
	Dictionary out;
	if (!built.has("arrays")) {
		out["node"] = Variant();
		out["info"] = "Brows: none grown (no skin in front of the eyes)";
		return out;
	}
	out["node"] = grown(built, "GeneratedBrows");
	out["info"] = String("Brows: ") + String::num_int64(built["hairs_left"]) + String(" + ") + String::num_int64(built["hairs_right"]) + String(" hairs, ") + String::num_int64(built["missed"]) +
			String(" missed the skin, ") + milliseconds_since(started) + String(" ms");
	return out;
}

// The lid rim rows of the left eye (MakeHuman's eyelash helper points) tied to the neutral body's nearest vertices, and the mirror for the right eye.
Dictionary HumanLabFace::lash_binds(const String &p_gender, const Ref<ArrayMesh> &p_body) {
	const Ref<FileAccess> file = FileAccess::open(String("res://assets/models/humans/") + p_gender.to_lower() + String("_lash_rows.json"), FileAccess::READ);
	if (file.is_null()) {
		return Dictionary();
	}
	const Dictionary data = JSON::parse_string(file->get_as_text());
	const Ref<HumanHairBody> neutral = HumanHair::prepare(p_body);
	Array plus;
	Array minus;
	const Array rows = data["rows"];
	for (int64_t r = 0; r < rows.size(); r++) {
		const Array row = rows[r];
		PackedVector3Array points;
		PackedVector3Array mirrored;
		for (int64_t i = 0; i < row.size(); i++) {
			const Array p = row[i];
			points.push_back(Vector3((real_t)(double)p[0], (real_t)(double)p[1], (real_t)(double)p[2]));
			mirrored.push_back(Vector3((real_t) - (double)p[0], (real_t)(double)p[1], (real_t)(double)p[2]));
		}
		plus.append(HumanBrows::bind_points(neutral, points));
		minus.append(HumanBrows::bind_points(neutral, mirrored));
	}
	Dictionary out;
	out["plus"] = plus;
	out["minus"] = minus;
	return out;
}

Dictionary HumanLabFace::lashes(const Ref<ArrayMesh> &p_body, const Ref<ArrayMesh> &p_eyes, const Dictionary &p_face_values, const Dictionary &p_binds, double p_length, double p_curl, double p_thickness) {
	const PackedVector3Array eyes = eye_centres(p_eyes, p_face_values);
	if (eyes.size() < 2 || p_binds.is_empty()) {
		return Dictionary();
	}
	const uint64_t started = Time::get_singleton()->get_ticks_usec();
	Dictionary params;
	params["eyes"] = eyes;
	params["rows_plus"] = p_binds["plus"];
	params["rows_minus"] = p_binds["minus"];
	params["length"] = p_length;
	params["curl"] = p_curl;
	params["thickness"] = p_thickness;
	params["seed"] = 1;
	const Dictionary built = HumanBrows::build_lashes(HumanHair::prepare(face_baked(p_body, p_face_values)), params);
	Dictionary out;
	if (!built.has("arrays")) {
		out["node"] = Variant();
		out["info"] = String();
		return out;
	}
	out["node"] = grown(built, "GeneratedLashes");
	out["info"] = String("  Lashes: ") + String::num_int64(built["hairs_upper"]) + String(" upper + ") + String::num_int64(built["hairs_lower"]) + String(" lower, ") + milliseconds_since(started) + String(" ms");
	return out;
}

#pragma once

// What the parts of bakers_native.cpp share.

#include "bakers_native.h"

#include "flora_meshes_native.h"
#include "planet_tile_native.h"

#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/sub_viewport.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/texture_layered.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <vector>

using namespace godot;

// ---------------------------------------------------------------------------------------------------------
// The fits (data)

#define FITS_CLASS(CLS)                                                                           \
	void CLS::_bind_methods() {                                                                   \
		ClassDB::bind_static_method(#CLS, D_METHOD("fits"), &CLS::fits);                          \
		ClassDB::bind_static_method(#CLS, D_METHOD("keys"), &CLS::keys);                          \
	}                                                                                             \
	Dictionary CLS::fits() { return CLS##_data(); }                                               \
	Array CLS::keys() { return CLS##_keys(); }

// The six bakers that only differ in shader, fit table and colour-match name.
#define SIMPLE_BAKER(CLS, FITS, SHADER, MATCH_EXPR)                                                                                 \
	void CLS::_bind_methods() {                                                                                                     \
		ClassDB::bind_method(D_METHOD("bake", "name", "seed_value"), &CLS::bake, DEFVAL(1.0));                                      \
	}                                                                                                                               \
	Signal CLS::bake(const String &p_name, double p_seed) {                                                                         \
		return BakeTicket::open(this, [this, p_name, p_seed](std::function<void(const Variant &)> p_emit) {                         \
			bake_async(p_name, p_seed, [p_emit](Ref<Image> p_image) { p_emit(p_image); });                                          \
		});                                                                                                                         \
	}                                                                                                                               \
	void CLS::bake_async(const String &p_name, double p_seed, ImageDone p_done) {                                                   \
		const Dictionary fit = Dictionary(FITS::fits())[p_name];                                                                    \
		Dictionary params;                                                                                                          \
		common_params(params, fit, p_seed);                                                                                         \
		Node *host = this;                                                                                                          \
		const String match_name = MATCH_EXPR;                                                                                       \
		BakeJob::render(this, shader_at(SHADER), params, SIZE, SIZE, true, [host, match_name, p_done](Ref<Image> p_image) {         \
			ColourMatch::apply(host, p_image, match_name, p_done);                                                                  \
		});                                                                                                                         \
	}

namespace bakers_shared {

using KV = std::pair<Variant, Variant>;

inline Dictionary D(std::initializer_list<KV> p_list) {
	Dictionary d;
	for (const KV &entry : p_list) {
		d[entry.first] = entry.second;
	}
	return d;
}

inline Array A(std::initializer_list<Variant> p_list) {
	Array a;
	for (const Variant &entry : p_list) {
		a.push_back(entry);
	}
	return a;
}

inline PackedFloat32Array PF(std::initializer_list<float> p_list) {
	PackedFloat32Array a;
	a.resize((int64_t)p_list.size());
	int64_t i = 0;
	for (float v : p_list) {
		a.set(i++, v);
	}
	return a;
}

#include "bake_fit_data.inc"

inline Ref<Shader> shader_at(const char *p_name) {
	return ResourceLoader::get_singleton()->load(String("res://shaders/world/") + p_name);
}

inline PackedVector3Array colours_of(const Array &p_colours) {
	PackedVector3Array out;
	for (int64_t i = 0; i < p_colours.size(); i++) {
		const Color c = p_colours[i];
		out.push_back(Vector3(c.r, c.g, c.b));
	}
	return out;
}

inline Vector3 vec3_of(const Color &p_c) {
	return Vector3(p_c.r, p_c.g, p_c.b);
}

inline double lookup(const std::map<std::string, double> &p_map, const String &p_name, double p_default) {
	auto found = p_map.find(std::string(p_name.utf8().get_data()));
	return found == p_map.end() ? p_default : found->second;
}

inline bool has_env(const char *p_name) {
	return OS::get_singleton()->has_environment(p_name);
}
inline const double GUIDE_MIX = 0.8; // how much the lumps follow the 16 x 16 picture of the photograph (0: fully procedural)

} // namespace bakers_shared

using namespace bakers_shared;

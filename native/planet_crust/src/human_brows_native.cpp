#include "human_brows_native.h"

#include "human_hair_native.h"

#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace godot {

namespace {

// the limits (see the header)
constexpr int HAIRS_MIN = 300, HAIRS_MAX = 1200;
constexpr double LENGTH_MIN = 0.0025, LENGTH_MAX = 0.022;
constexpr double WIDTH_MIN = 0.00025, WIDTH_MAX = 0.0015;
constexpr double ROOT_X_MIN = 0.008, ROOT_X_MAX = 0.058;
constexpr double ROOT_Z_MIN = 0.003, ROOT_Z_MAX = 0.030;
constexpr double BAND_HALF_MAX = 0.007;
constexpr double LIFT_MAX = 0.002;
// calibrated against the renders of the stored brows (the same shader and colour): the measured widths and counts, drawn as they were measured, came out much heavier
constexpr double WIDTH_TUNE = 0.58, DENSITY_TUNE = 0.75, LENGTH_TUNE = 0.82;
constexpr int POINTS = 4; // points a hair, two vertices each: 6 vertices
const double TAPER[POINTS] = { 1.0, 0.95, 0.75, 0.3 };
constexpr double REFERENCE_EYE_GAP = 0.0587; // the eye centres' distance of the bodies the styles were measured on

struct Dice {
	uint64_t state;
	explicit Dice(uint64_t p_seed) :
			state(p_seed * 0x9E3779B97F4A7C15ULL + 0x632BE59BD9B4E019ULL) {}
	uint64_t next() {
		state += 0x9E3779B97F4A7C15ULL;
		uint64_t z = state;
		z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
		z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
		return z ^ (z >> 31);
	}
	double unit() { return double(next() >> 11) * (1.0 / 9007199254740992.0); }
	double range(double p_low, double p_high) { return p_low + (p_high - p_low) * unit(); }
};

double read(const Dictionary &p_params, const char *p_key, double p_default) {
	const Variant value = p_params.get(p_key, p_default);
	const Variant::Type type = value.get_type();
	return (type == Variant::FLOAT || type == Variant::INT) ? double(value) : p_default;
}

// a curve along the brow: points (s from the head to the tail, value)
using Curve = std::vector<Vector2>;

Curve curve_from(const Variant &p_value) {
	Curve curve;
	if (p_value.get_type() == Variant::PACKED_VECTOR2_ARRAY) {
		const PackedVector2Array array = p_value;
		for (int i = 0; i < array.size(); i++) {
			curve.push_back(array[i]);
		}
	}
	std::sort(curve.begin(), curve.end(), [](const Vector2 &a, const Vector2 &b) { return a.x < b.x; });
	return curve;
}

double sample(const Curve &p_curve, double p_s, double p_default) {
	if (p_curve.empty()) {
		return p_default;
	}
	if (p_s <= double(p_curve.front().x)) {
		return double(p_curve.front().y);
	}
	for (size_t i = 1; i < p_curve.size(); i++) {
		if (p_s <= double(p_curve[i].x)) {
			const double a = double(p_curve[i - 1].x), b = double(p_curve[i].x);
			const double t = b > a ? (p_s - a) / (b - a) : 0.0;
			return double(p_curve[i - 1].y) + (double(p_curve[i].y) - double(p_curve[i - 1].y)) * t;
		}
	}
	return double(p_curve.back().y);
}

struct Style {
	double x_head = 13.0, x_tail = 56.0;   // mm from the midline
	double per_cm2 = 230.0;                // hairs a square centimetre of the band
	double width = 0.95;                   // mm at the root
	Curve z_mid, half, length, angle, density;
};

PackedVector2Array pairs(std::initializer_list<std::pair<float, float>> p_values) {
	PackedVector2Array array;
	for (const auto &v : p_values) {
		array.push_back(Vector2(v.first, v.second));
	}
	return array;
}

Dictionary make_style(double p_head, double p_tail, double p_per_cm2, double p_width, const PackedVector2Array &p_z, const PackedVector2Array &p_half, const PackedVector2Array &p_length, const PackedVector2Array &p_angle, const PackedVector2Array &p_density) {
	Dictionary d;
	d["x_head"] = p_head;
	d["x_tail"] = p_tail;
	d["per_cm2"] = p_per_cm2 * DENSITY_TUNE;
	d["width"] = p_width * WIDTH_TUNE;
	d["z_mid"] = p_z;
	d["half"] = p_half;
	PackedVector2Array shorter = p_length;
	for (int i = 0; i < shorter.size(); i++) {
		shorter.set(i, Vector2(shorter[i].x, shorter[i].y * real_t(LENGTH_TUNE)));
	}
	d["length"] = shorter;
	d["angle"] = p_angle;
	d["density"] = p_density;
	return d;
}

const char *const STYLE_NAMES[4] = { "thick_flat", "thin_straight", "thick_arched", "medium_arched" };

Style style_from(const Dictionary &p_dictionary) {
	Style s;
	s.x_head = read(p_dictionary, "x_head", s.x_head);
	s.x_tail = read(p_dictionary, "x_tail", s.x_tail);
	s.per_cm2 = read(p_dictionary, "per_cm2", s.per_cm2);
	s.width = read(p_dictionary, "width", s.width);
	s.z_mid = curve_from(p_dictionary.get("z_mid", Variant()));
	s.half = curve_from(p_dictionary.get("half", Variant()));
	s.length = curve_from(p_dictionary.get("length", Variant()));
	s.angle = curve_from(p_dictionary.get("angle", Variant()));
	s.density = curve_from(p_dictionary.get("density", Variant()));
	return s;
}

// the skin in front of one brow: the body triangles near it (a ray from the front, along -Z, hits the first one)
struct Skin {
	const HumanHairBody *body = nullptr;
	std::vector<int> triangles; // first index of each triangle in body->indices

	// the nearest hit of a ray from (x, y, z_from) going toward -Z: the position, the interpolated normal, the body vertex nearest the hit
	bool cast(double p_x, double p_y, double p_z_from, Vector3 &r_point, Vector3 &r_normal, int &r_vertex) const {
		bool found = false;
		double best_z = -1e30;
		for (int t : triangles) {
			const int ia = body->indices[size_t(t)], ib = body->indices[size_t(t) + 1], ic = body->indices[size_t(t) + 2];
			const Vector3 &a = body->vertices[size_t(ia)], &b = body->vertices[size_t(ib)], &c = body->vertices[size_t(ic)];
			// barycentric in the xy plane (the ray is along z): solve for u, v with p = a + u (b - a) + v (c - a)
			const double d00 = double(b.x - a.x), d01 = double(c.x - a.x), d10 = double(b.y - a.y), d11 = double(c.y - a.y);
			const double det = d00 * d11 - d01 * d10;
			if (std::abs(det) < 1e-14) {
				continue;
			}
			const double px = p_x - double(a.x), py = p_y - double(a.y);
			const double u = (px * d11 - d01 * py) / det;
			const double v = (d00 * py - px * d10) / det;
			if (u < 0.0 || v < 0.0 || u + v > 1.0) {
				continue;
			}
			const double z = double(a.z) + u * double(b.z - a.z) + v * double(c.z - a.z);
			if (z > p_z_from || z <= best_z) {
				continue;
			}
			best_z = z;
			found = true;
			const double w = 1.0 - u - v;
			r_point = Vector3(real_t(p_x), real_t(p_y), real_t(z));
			r_normal = body->normals[size_t(ia)] * real_t(w) + body->normals[size_t(ib)] * real_t(u) + body->normals[size_t(ic)] * real_t(v);
			r_vertex = (w >= u && w >= v) ? ia : (u >= v ? ib : ic);
		}
		if (found) {
			r_normal = r_normal.normalized();
		}
		return found;
	}
};

} // namespace

void HumanBrows::_bind_methods() {
	ClassDB::bind_static_method("HumanBrows", D_METHOD("build_arrays", "body", "params"), &HumanBrows::build_arrays);
	ClassDB::bind_static_method("HumanBrows", D_METHOD("style_names"), &HumanBrows::style_names);
	ClassDB::bind_static_method("HumanBrows", D_METHOD("style", "name"), &HumanBrows::style);
	ClassDB::bind_static_method("HumanBrows", D_METHOD("default_params"), &HumanBrows::default_params);
	ClassDB::bind_static_method("HumanBrows", D_METHOD("default_params_for", "gender"), &HumanBrows::default_params_for);
	ClassDB::bind_static_method("HumanBrows", D_METHOD("bind_points", "body", "points"), &HumanBrows::bind_points);
	ClassDB::bind_static_method("HumanBrows", D_METHOD("build_lashes", "body", "params"), &HumanBrows::build_lashes);
}

PackedStringArray HumanBrows::style_names() {
	PackedStringArray names;
	for (const char *name : STYLE_NAMES) {
		names.push_back(name);
	}
	return names;
}

// default_params() with the layout of this body (MakeHuman places a woman's brows about 4 mm higher over the eye centre and about 4 % closer to the midline than a man's:
// measured against the stored layouts by tests/manual/humans/human_brows_compare.gd)
Dictionary HumanBrows::default_params_for(const String &p_gender) {
	Dictionary d = default_params();
	if (p_gender.to_lower() == "female") {
		d["layout_shift"] = 4.0;
		d["layout_scale"] = 0.96;
	}
	return d;
}

Dictionary HumanBrows::default_params() {
	Dictionary d;
	d["seed"] = 1;
	d["style"] = "thick_arched";
	d["height"] = 3.0;      // mm over the measured layouts (they sit low: the lower border about 8 mm over the eye centre)
	d["layout_shift"] = 0.0; // mm: the layout itself moved up (a woman's brow sits higher over the eye: default_params_for)
	d["layout_scale"] = 1.0; // the root extent from the midline x this (a narrower face)
	d["thickness"] = 1.0;
	d["fullness"] = 1.0;
	return d;
}

// The four layouts, measured on the stored Mindfront brows (AGENT_TASKS/105: tools/blender/brows/brow_baseline.py); mm from the midline / over the eye centre.
Dictionary HumanBrows::style(const String &p_name) {
	if (p_name == "thick_flat") {
		return make_style(9.0, 56.0, 255.0, 1.15,
				pairs({ { 0.0f, 10.5f }, { 0.3f, 11.5f }, { 0.6f, 12.0f }, { 1.0f, 11.0f } }),
				pairs({ { 0.0f, 4.0f }, { 0.25f, 5.0f }, { 0.5f, 5.5f }, { 0.75f, 5.0f }, { 1.0f, 3.5f } }),
				pairs({ { 0.0f, 5.0f }, { 0.25f, 8.0f }, { 0.5f, 10.0f }, { 0.75f, 10.0f }, { 1.0f, 8.0f } }),
				pairs({ { 0.0f, 75.0f }, { 0.25f, 40.0f }, { 0.5f, 15.0f }, { 0.75f, 0.0f }, { 1.0f, -15.0f } }),
				pairs({ { 0.0f, 1.0f }, { 0.3f, 1.1f }, { 0.6f, 1.0f }, { 1.0f, 0.6f } }));
	}
	if (p_name == "thin_straight") {
		return make_style(15.0, 56.0, 235.0, 0.6,
				pairs({ { 0.0f, 10.5f }, { 0.5f, 12.0f }, { 1.0f, 11.0f } }),
				pairs({ { 0.0f, 3.0f }, { 0.5f, 3.5f }, { 1.0f, 2.5f } }),
				pairs({ { 0.0f, 3.0f }, { 0.25f, 5.0f }, { 0.5f, 6.0f }, { 0.75f, 6.5f }, { 1.0f, 5.0f } }),
				pairs({ { 0.0f, 60.0f }, { 0.25f, 30.0f }, { 0.5f, 10.0f }, { 0.75f, -5.0f }, { 1.0f, -15.0f } }),
				pairs({ { 0.0f, 1.0f }, { 0.4f, 1.1f }, { 1.0f, 0.7f } }));
	}
	if (p_name == "medium_arched") {
		return make_style(12.0, 55.0, 195.0, 1.3,
				pairs({ { 0.0f, 9.0f }, { 0.25f, 12.0f }, { 0.5f, 14.5f }, { 0.75f, 13.0f }, { 1.0f, 10.0f } }),
				pairs({ { 0.0f, 4.0f }, { 0.25f, 5.0f }, { 0.5f, 6.0f }, { 0.75f, 5.5f }, { 1.0f, 4.0f } }),
				pairs({ { 0.0f, 4.0f }, { 0.25f, 7.0f }, { 0.5f, 10.0f }, { 0.75f, 12.0f }, { 1.0f, 9.0f } }),
				pairs({ { 0.0f, 70.0f }, { 0.25f, 35.0f }, { 0.5f, 15.0f }, { 0.75f, -5.0f }, { 1.0f, -25.0f } }),
				pairs({ { 0.0f, 1.0f }, { 0.3f, 1.1f }, { 0.6f, 1.0f }, { 1.0f, 0.55f } }));
	}
	// "thick_arched" (also the answer for an unknown name)
	return make_style(13.0, 56.0, 260.0, 0.95,
			pairs({ { 0.0f, 12.9f }, { 0.25f, 14.3f }, { 0.5f, 15.0f }, { 0.75f, 14.6f }, { 1.0f, 12.6f } }),
			pairs({ { 0.0f, 3.5f }, { 0.25f, 4.5f }, { 0.5f, 5.0f }, { 0.75f, 4.5f }, { 1.0f, 3.0f } }),
			pairs({ { 0.0f, 5.0f }, { 0.25f, 8.0f }, { 0.5f, 11.0f }, { 0.75f, 13.0f }, { 1.0f, 9.0f } }),
			pairs({ { 0.0f, 70.0f }, { 0.25f, 35.0f }, { 0.5f, 15.0f }, { 0.75f, -5.0f }, { 1.0f, -25.0f } }),
			pairs({ { 0.0f, 1.0f }, { 0.3f, 1.1f }, { 0.6f, 1.0f }, { 1.0f, 0.55f } }));
}

namespace {

// the arrays and the blend shapes of the ribbons a builder collected (the layout of HumanBodyHair's: CUSTOM0 x -1 = no guide, a static hair); every vertex follows its bound body vertex
struct Ribbons {
	std::vector<Vector3> vertices, normals, tangents;
	std::vector<Vector2> uvs;
	std::vector<Color> colors;
	std::vector<float> s;
	std::vector<int> bound, indices;
};

void finish_arrays(Dictionary &r_built, const Ref<HumanHairBody> &p_body, const Ribbons &p_ribbons) {
	const std::vector<Vector3> &out_vertices = p_ribbons.vertices, &out_normals = p_ribbons.normals, &out_tangents = p_ribbons.tangents;
	const std::vector<Vector2> &out_uvs = p_ribbons.uvs;
	const std::vector<Color> &out_colors = p_ribbons.colors;
	const std::vector<float> &out_s = p_ribbons.s;
	const std::vector<int> &out_bound = p_ribbons.bound, &out_indices = p_ribbons.indices;
	const int out_count = int(out_vertices.size());
	PackedVector3Array vertex_array, normal_array;
	PackedVector2Array uv_array, rest_array;
	PackedColorArray color_array;
	PackedFloat32Array tangent_array, custom_array;
	PackedInt32Array index_array;
	vertex_array.resize(out_count);
	normal_array.resize(out_count);
	uv_array.resize(out_count);
	rest_array.resize(out_count);
	color_array.resize(out_count);
	tangent_array.resize(int64_t(out_count) * 4);
	custom_array.resize(int64_t(out_count) * 4);
	for (int i = 0; i < out_count; i++) {
		vertex_array.set(i, out_vertices[size_t(i)]);
		normal_array.set(i, out_normals[size_t(i)]);
		uv_array.set(i, out_uvs[size_t(i)]);
		rest_array.set(i, Vector2(out_vertices[size_t(i)].x + out_vertices[size_t(i)].y, out_vertices[size_t(i)].z + out_vertices[size_t(i)].y));
		color_array.set(i, out_colors[size_t(i)]);
		tangent_array.set(int64_t(i) * 4, float(out_tangents[size_t(i)].x));
		tangent_array.set(int64_t(i) * 4 + 1, float(out_tangents[size_t(i)].y));
		tangent_array.set(int64_t(i) * 4 + 2, float(out_tangents[size_t(i)].z));
		tangent_array.set(int64_t(i) * 4 + 3, 1.0f);
		custom_array.set(int64_t(i) * 4, -1.0f);
		custom_array.set(int64_t(i) * 4 + 1, out_s[size_t(i)]);
		custom_array.set(int64_t(i) * 4 + 2, 0.0f);
		custom_array.set(int64_t(i) * 4 + 3, 0.0f);
	}
	index_array.resize(int64_t(out_indices.size()));
	for (size_t i = 0; i < out_indices.size(); i++) {
		index_array.set(int64_t(i), out_indices[i]);
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertex_array;
	arrays[Mesh::ARRAY_NORMAL] = normal_array;
	arrays[Mesh::ARRAY_COLOR] = color_array;
	arrays[Mesh::ARRAY_TANGENT] = tangent_array;
	arrays[Mesh::ARRAY_TEX_UV] = uv_array;
	arrays[Mesh::ARRAY_TEX_UV2] = rest_array;
	arrays[Mesh::ARRAY_INDEX] = index_array;
	arrays[Mesh::ARRAY_CUSTOM0] = custom_array;

	// --- the blend shapes: every vertex moves with its bound body vertex (NORMALIZED: full positions, the base normals and tangents)
	Array blend_arrays;
	PackedStringArray blend_names;
	for (size_t s = 0; s < p_body->shape_deltas.size(); s++) {
		const std::vector<Vector3> &delta = p_body->shape_deltas[s];
		PackedVector3Array positions;
		positions.resize(out_count);
		for (int i = 0; i < out_count; i++) {
			positions.set(i, out_vertices[size_t(i)] + delta[size_t(out_bound[size_t(i)])]);
		}
		Array shape;
		shape.resize(Mesh::ARRAY_MAX);
		shape[Mesh::ARRAY_VERTEX] = positions;
		shape[Mesh::ARRAY_NORMAL] = normal_array;
		shape[Mesh::ARRAY_TANGENT] = tangent_array;
		blend_arrays.push_back(shape);
		blend_names.push_back(String(p_body->shape_names[s]));
	}
	r_built["arrays"] = arrays;
	r_built["blend_arrays"] = blend_arrays;
	r_built["blend_names"] = blend_names;
}

} // namespace

Dictionary HumanBrows::build_arrays(const Ref<HumanHairBody> &p_body, const Dictionary &p_params) {
	Dictionary built;
	built["hairs"] = 0;
	built["hairs_left"] = 0;
	built["hairs_right"] = 0;
	built["missed"] = 0;
	built["vertex_count"] = 0;
	if (p_body.is_null() || !p_body->is_valid() || !p_params.has("eyes")) {
		return built;
	}
	const PackedVector3Array eyes = p_params["eyes"];
	if (eyes.size() < 2) {
		return built;
	}
	Style style;
	if (p_params.get("style", Variant()).get_type() == Variant::DICTIONARY) {
		style = style_from(p_params["style"]);
	} else {
		style = style_from(HumanBrows::style(String(p_params.get("style", "thick_arched"))));
	}
	const uint64_t seed = uint64_t(int64_t(read(p_params, "seed", 1.0)));
	const double raise = (Math::clamp(read(p_params, "height", 3.0), -4.0, 10.0) + Math::clamp(read(p_params, "layout_shift", 0.0), -2.0, 8.0)) * 1e-3;
	const double layout_scale = Math::clamp(read(p_params, "layout_scale", 1.0), 0.85, 1.1);
	const double thickness = Math::clamp(read(p_params, "thickness", 1.0), 0.5, 1.5);
	const double fullness = Math::clamp(read(p_params, "fullness", 1.0), 0.5, 1.5);

	// the face's size against the bodies the styles were measured on (the eye gap), kept near 1
	const Vector3 eye_plus = eyes[0].x >= eyes[1].x ? eyes[0] : eyes[1];
	const Vector3 eye_minus = eyes[0].x >= eyes[1].x ? eyes[1] : eyes[0];
	const double midline = double(eye_plus.x + eye_minus.x) * 0.5;
	const double face_scale = Math::clamp(double(eye_plus.x - eye_minus.x) / REFERENCE_EYE_GAP, 0.85, 1.15) * layout_scale;

	std::vector<Vector3> out_vertices, out_normals, out_tangents;
	std::vector<Vector2> out_uvs;
	std::vector<Color> out_colors;
	std::vector<float> out_s;
	std::vector<int> out_bound, out_indices;
	PackedVector3Array roots;
	int hairs_side[2] = { 0, 0 };
	int missed = 0;

	for (int side_index = 0; side_index < 2; side_index++) {
		const double side = side_index == 0 ? 1.0 : -1.0;
		const Vector3 eye = side_index == 0 ? eye_plus : eye_minus;

		Skin skin;
		skin.body = p_body.ptr();
		for (size_t t = 0; t + 2 < p_body->indices.size(); t += 3) {
			bool near = false;
			for (int c = 0; c < 3; c++) {
				const Vector3 &p = p_body->vertices[size_t(p_body->indices[t + size_t(c)])];
				if (std::abs(double(p.x) - midline - side * 0.035) < 0.06 && double(p.y) > double(eye.y) - 0.012 && double(p.y) < double(eye.y) + 0.05 && double(p.z) > double(eye.z) - 0.06) {
					near = true;
					break;
				}
			}
			if (near) {
				skin.triangles.push_back(int(t));
			}
		}
		if (skin.triangles.empty()) {
			continue;
		}

		// the band's area (mm2) from the curves: the number of hairs
		const double head = std::max(style.x_head * face_scale * 1e-3, ROOT_X_MIN), tail = std::min(style.x_tail * face_scale * 1e-3, ROOT_X_MAX);
		double area_mm2 = 0.0, density_peak = 0.0;
		const int steps = 80;
		for (int k = 0; k < steps; k++) {
			const double s = (double(k) + 0.5) / double(steps);
			const double half_mm = std::min(sample(style.half, s, 4.0), BAND_HALF_MAX * 1e3);
			const double rel = sample(style.density, s, 1.0);
			area_mm2 += 2.0 * half_mm * ((tail - head) * 1e3) / double(steps) * rel;
			density_peak = std::max(density_peak, rel);
		}
		const int count = Math::clamp(int(area_mm2 / 100.0 * style.per_cm2 * fullness), HAIRS_MIN, HAIRS_MAX);

		for (int i = 0; i < count; i++) {
			Dice dice(seed * 0x2545F4914F6CDD1DULL + uint64_t(side_index) * 0x9E3779B97F4A7C15ULL + uint64_t(i) * 0xD1B54A32D192ED03ULL);
			// where along the brow: by the density curve (rejection)
			double s = dice.unit();
			for (int tries = 0; tries < 12 && dice.unit() * density_peak > sample(style.density, s, 1.0); tries++) {
				s = dice.unit();
			}
			const double half = std::min(sample(style.half, s, 4.0) * 1e-3, BAND_HALF_MAX) * face_scale;
			const double x = (head + s * (tail - head));
			const double z = Math::clamp((sample(style.z_mid, s, 12.0) * 1e-3 + raise) * face_scale + dice.range(-1.0, 1.0) * half, ROOT_Z_MIN, ROOT_Z_MAX);
			const double px = midline + side * x;
			const double py = double(eye.y) + z;
			Vector3 root, normal;
			int bound = -1;
			if (!skin.cast(px, py, double(eye.z) + 0.1, root, normal, bound)) {
				missed++;
				continue;
			}
			// the direction in the skin plane: the tail direction (away from the midline) turned toward "up" by the angle curve
			Vector3 tail_dir = Vector3(real_t(side), 0.0f, 0.0f);
			tail_dir = (tail_dir - normal * normal.dot(tail_dir));
			if (tail_dir.length() < 1e-4f) {
				continue;
			}
			tail_dir = tail_dir.normalized();
			Vector3 up = normal.cross(tail_dir).normalized();
			if (up.y < 0.0f) {
				up = -up;
			}
			const double angle = Math::deg_to_rad(sample(style.angle, s, 15.0) + dice.range(-9.0, 9.0));
			const Vector3 direction = (tail_dir * real_t(std::cos(angle)) + up * real_t(std::sin(angle))).normalized();
			const double length = Math::clamp(sample(style.length, s, 8.0) * 1e-3 * dice.range(0.7, 1.05), LENGTH_MIN, LENGTH_MAX);
			const double lift = std::min(0.10 * length, LIFT_MAX);
			const double width = Math::clamp(style.width * 1e-3 * thickness * dice.range(0.8, 1.2), WIDTH_MIN, WIDTH_MAX);

			Vector3 points[POINTS];
			for (int k = 0; k < POINTS; k++) {
				const double t = double(k) / double(POINTS - 1);
				Vector3 q = root + normal * real_t(0.0004 + lift * std::sin(t * 1.6)) + direction * real_t(length * t);
				// settle onto the skin: under the skin at this spot, lift to 0.3 mm over it
				Vector3 hit_point, hit_normal;
				int hit_vertex = -1;
				if (skin.cast(double(q.x), double(q.y), double(q.z) + 0.02, hit_point, hit_normal, hit_vertex)) {
					const double above = double((q - hit_point).dot(hit_normal));
					if (above < 0.0003) {
						q += hit_normal * real_t(0.0003 - above);
					}
				}
				points[k] = q;
			}
			const Vector3 across = direction.cross(normal).normalized();
			const float brightness = float(dice.unit());
			const float random = float(dice.unit());
			const Color colour(brightness, random, 0.0f, 1.0f);
			const int first = int(out_vertices.size());
			for (int k = 0; k < POINTS; k++) {
				const double sv = double(k) / double(POINTS - 1);
				for (int e = 0; e < 2; e++) {
					out_vertices.push_back(points[k] + across * real_t(width * TAPER[k] * (e == 0 ? -0.5 : 0.5)));
					out_normals.push_back(normal);
					out_tangents.push_back(direction);
					out_uvs.push_back(Vector2(float(e), float(sv)));
					out_colors.push_back(colour);
					out_s.push_back(float(sv));
					out_bound.push_back(bound);
				}
			}
			for (int k = 0; k + 1 < POINTS; k++) {
				const int l0 = first + 2 * k, r0 = l0 + 1, l1 = l0 + 2, r1 = l0 + 3;
				out_indices.insert(out_indices.end(), { l0, r0, r1, l0, r1, l1 });
			}
			roots.push_back(root);
			hairs_side[side_index]++;
		}
	}

	const int out_count = int(out_vertices.size());
	built["hairs"] = hairs_side[0] + hairs_side[1];
	built["hairs_left"] = hairs_side[0];
	built["hairs_right"] = hairs_side[1];
	built["missed"] = missed;
	built["vertex_count"] = out_count;
	built["roots"] = roots;
	built["midline"] = midline;
	built["face_scale"] = face_scale;
	if (out_count == 0) {
		return built;
	}

	Ribbons ribbons;
	ribbons.vertices = std::move(out_vertices);
	ribbons.normals = std::move(out_normals);
	ribbons.tangents = std::move(out_tangents);
	ribbons.uvs = std::move(out_uvs);
	ribbons.colors = std::move(out_colors);
	ribbons.s = std::move(out_s);
	ribbons.bound = std::move(out_bound);
	ribbons.indices = std::move(out_indices);
	finish_arrays(built, p_body, ribbons);
	return built;
}

Dictionary HumanBrows::bind_points(const Ref<HumanHairBody> &p_body, const PackedVector3Array &p_points) {
	Dictionary result;
	PackedInt32Array vertices;
	PackedVector3Array offsets;
	if (p_body.is_valid() && p_body->is_valid()) {
		for (int i = 0; i < p_points.size(); i++) {
			int best = 0;
			double best_distance = 1e30;
			for (size_t v = 0; v < p_body->vertices.size(); v++) {
				const double d = double((p_body->vertices[v] - p_points[i]).length_squared());
				if (d < best_distance) {
					best_distance = d;
					best = int(v);
				}
			}
			vertices.push_back(best);
			offsets.push_back(p_points[i] - p_body->vertices[size_t(best)]);
		}
	}
	result["vertices"] = vertices;
	result["offsets"] = offsets;
	return result;
}

namespace {

constexpr int LASHES_MIN = 60, LASHES_MAX = 420;
constexpr double LASH_LENGTH_MIN = 0.002, LASH_LENGTH_MAX = 0.014;
constexpr double LASH_WIDTH_MIN = 0.00008, LASH_WIDTH_MAX = 0.0006;
constexpr double LASH_WIDTH = 0.00024;      // m at the root, calibrated against the stored lashes' renders
constexpr double UPPER_PER_MM = 5.5, LOWER_PER_MM = 2.8; // lashes a millimetre of the lid rim (an upper lid has about twice the lashes of a lower one)

// a lid-rim row on the baked body, ordered from the inner corner to the outer one
struct Row {
	std::vector<Vector3> points;
	std::vector<int> bound;
	std::vector<double> along; // cumulative length
	double length = 0.0;
	double mean_y = 0.0;
};

Row make_row(const Ref<HumanHairBody> &p_body, const Variant &p_bind, double p_side) {
	Row row;
	const Dictionary bind = p_bind.get_type() == Variant::DICTIONARY ? Dictionary(p_bind) : Dictionary();
	const PackedInt32Array vertices = bind.get("vertices", PackedInt32Array());
	const PackedVector3Array offsets = bind.get("offsets", PackedVector3Array());
	struct Point {
		Vector3 position;
		int bound;
	};
	std::vector<Point> points;
	for (int i = 0; i < vertices.size() && i < offsets.size(); i++) {
		if (vertices[i] < 0 || size_t(vertices[i]) >= p_body->vertices.size()) {
			continue;
		}
		points.push_back({ p_body->vertices[size_t(vertices[i])] + offsets[i], vertices[i] });
	}
	std::sort(points.begin(), points.end(), [p_side](const Point &a, const Point &b) { return double(a.position.x) * p_side < double(b.position.x) * p_side; });
	double sum_y = 0.0;
	for (const Point &pt : points) {
		if (!row.points.empty() && (pt.position - row.points.back()).length() < 1e-5f) {
			continue; // (two helper points on one spot)
		}
		row.along.push_back(row.points.empty() ? 0.0 : row.along.back() + double((pt.position - row.points.back()).length()));
		row.points.push_back(pt.position);
		row.bound.push_back(pt.bound);
		sum_y += double(pt.position.y);
	}
	row.length = row.along.empty() ? 0.0 : row.along.back();
	row.mean_y = row.points.empty() ? 0.0 : sum_y / double(row.points.size());
	return row;
}

} // namespace

Dictionary HumanBrows::build_lashes(const Ref<HumanHairBody> &p_body, const Dictionary &p_params) {
	Dictionary built;
	built["hairs"] = 0;
	built["hairs_upper"] = 0;
	built["hairs_lower"] = 0;
	built["vertex_count"] = 0;
	built["rim_off"] = 0.0;
	if (p_body.is_null() || !p_body->is_valid() || !p_params.has("eyes") || !p_params.has("rows_plus") || !p_params.has("rows_minus")) {
		return built;
	}
	const PackedVector3Array eyes = p_params["eyes"];
	if (eyes.size() < 2) {
		return built;
	}
	const uint64_t seed = uint64_t(int64_t(read(p_params, "seed", 1.0)));
	const double length_scale = Math::clamp(read(p_params, "length", 1.0), 0.5, 1.5);
	const double curl = Math::clamp(read(p_params, "curl", 0.6), 0.0, 1.0);
	const double thickness = Math::clamp(read(p_params, "thickness", 1.0), 0.5, 1.5);
	const double fullness = Math::clamp(read(p_params, "fullness", 1.0), 0.5, 1.5);
	const Vector3 eye_plus = eyes[0].x >= eyes[1].x ? eyes[0] : eyes[1];
	const Vector3 eye_minus = eyes[0].x >= eyes[1].x ? eyes[1] : eyes[0];

	Ribbons ribbons;
	int hairs_side[2] = { 0, 0 }, hairs_kind[2] = { 0, 0 };
	PackedVector3Array roots;
	double rim_off = 0.0;
	for (int side_index = 0; side_index < 2; side_index++) {
		const double side = side_index == 0 ? 1.0 : -1.0;
		const Vector3 eye = side_index == 0 ? eye_plus : eye_minus;
		const Array binds = p_params[side_index == 0 ? "rows_plus" : "rows_minus"];
		if (binds.size() < 2) {
			continue;
		}
		Row rows[2] = { make_row(p_body, binds[0], side), make_row(p_body, binds[1], side) };
		if (rows[0].points.size() < 2 || rows[1].points.size() < 2) {
			continue;
		}
		if (rows[0].mean_y < rows[1].mean_y) {
			std::swap(rows[0], rows[1]); // rows[0] is the upper lid
		}
		for (int kind = 0; kind < 2; kind++) {
			const bool upper = kind == 0;
			const Row &row = rows[kind];
			const int count = Math::clamp(int(row.length * 1e3 * (upper ? UPPER_PER_MM : LOWER_PER_MM) * fullness), LASHES_MIN / 2, LASHES_MAX);
			for (int i = 0; i < count; i++) {
				Dice dice(seed * 0x2545F4914F6CDD1DULL + uint64_t(side_index * 2 + kind) * 0x9E3779B97F4A7C15ULL + uint64_t(i) * 0xD1B54A32D192ED03ULL);
				// along the lid, with fewer lashes at the inner corner and the very outer end
				double u = dice.unit();
				for (int tries = 0; tries < 8; tries++) {
					const double w = upper ? (u < 0.15 ? 0.35 + u * 4.0 : (u > 0.9 ? 1.0 - (u - 0.9) * 5.0 : 1.0)) : (u < 0.2 ? 0.3 + u * 3.0 : (u > 0.85 ? 1.0 - (u - 0.85) * 4.0 : 1.0));
					if (dice.unit() <= w) {
						break;
					}
					u = dice.unit();
				}
				const double target = u * row.length;
				size_t seg = 1;
				while (seg + 1 < row.along.size() && row.along[seg] < target) {
					seg++;
				}
				const double seg_length = std::max(row.along[seg] - row.along[seg - 1], 1e-9);
				const double t_seg = Math::clamp((target - row.along[seg - 1]) / seg_length, 0.0, 1.0);
				const Vector3 root = row.points[seg - 1].lerp(row.points[seg], real_t(t_seg));
				const int bound = t_seg < 0.5 ? row.bound[seg - 1] : row.bound[seg];
				const Vector3 tangent = (row.points[seg] - row.points[seg - 1]).normalized();
				// the lash leaves the eye along the line from the eyeball's centre through the rim point, not along the lid
				Vector3 radial = root - eye;
				radial = (radial - tangent * tangent.dot(radial)).normalized();
				const double outer = Math::clamp((u - 0.5) * 2.0, -1.0, 1.0); // -1 inner corner .. +1 outer corner
				const Vector3 outward(real_t(side), 0.0f, 0.0f);
				const double base_length = upper ? (0.0085 + 0.0035 * std::sin(u * Math_PI) - 0.002 * std::max(0.0, -outer)) : (0.0045 + 0.0020 * std::sin(u * Math_PI));
				const double length = Math::clamp(base_length * length_scale * dice.range(0.75, 1.1), LASH_LENGTH_MIN, LASH_LENGTH_MAX);
				const double jitter = dice.range(-0.06, 0.06);
				const double width = Math::clamp(LASH_WIDTH * thickness * dice.range(0.8, 1.2), LASH_WIDTH_MIN, LASH_WIDTH_MAX);

				Vector3 points[POINTS];
				points[0] = root;
				Vector3 position = root;
				for (int k = 1; k < POINTS; k++) {
					const double t = double(k - 1) / double(POINTS - 1);
					// an upper lash starts forward and a little up and curls up along its length; a lower one starts forward and a little down, and turns up at its tip
					const double tilt = upper ? (0.2 + (0.4 + 1.2 * curl) * t) : (-0.3 + (0.15 + 0.7 * curl) * t);
					const Vector3 d = (radial + Vector3(0.0f, real_t(tilt + jitter), 0.0f) + outward * real_t(0.35 * outer * (0.4 + t))).normalized();
					position += d * real_t(length / double(POINTS - 1));
					points[k] = position;
				}
				const Vector3 first_direction = (points[1] - points[0]).normalized();
				const Vector3 across = tangent;
				Vector3 face = across.cross(first_direction);
				if (face.length() < 1e-5f) {
					face = radial;
				}
				face = face.normalized();
				const float brightness = float(dice.unit());
				const float random = float(dice.unit());
				const Color colour(brightness, random, 0.0f, 1.0f);
				const int first = int(ribbons.vertices.size());
				for (int k = 0; k < POINTS; k++) {
					const double sv = double(k) / double(POINTS - 1);
					const Vector3 along_hair = (points[std::min(k + 1, POINTS - 1)] - points[std::max(k - 1, 0)]).normalized();
					for (int e = 0; e < 2; e++) {
						ribbons.vertices.push_back(points[k] + across * real_t(width * TAPER[k] * (e == 0 ? -0.5 : 0.5)));
						ribbons.normals.push_back(face);
						ribbons.tangents.push_back(along_hair);
						ribbons.uvs.push_back(Vector2(float(e), float(sv)));
						ribbons.colors.push_back(colour);
						ribbons.s.push_back(float(sv));
						ribbons.bound.push_back(bound);
					}
				}
				for (int k = 0; k + 1 < POINTS; k++) {
					const int l0 = first + 2 * k, r0 = l0 + 1, l1 = l0 + 2, r1 = l0 + 3;
					ribbons.indices.insert(ribbons.indices.end(), { l0, r0, r1, l0, r1, l1 });
				}
				// how far the root is from the row's line (it lies on it by construction: the check of the build)
				rim_off = std::max(rim_off, double((root - row.points[seg - 1]).cross(tangent).length()));
				roots.push_back(root);
				hairs_side[side_index]++;
				hairs_kind[kind]++;
			}
		}
	}
	built["hairs"] = hairs_side[0] + hairs_side[1];
	built["hairs_plus"] = hairs_side[0];
	built["hairs_minus"] = hairs_side[1];
	built["hairs_upper"] = hairs_kind[0];
	built["hairs_lower"] = hairs_kind[1];
	built["vertex_count"] = int(ribbons.vertices.size());
	built["rim_off"] = rim_off;
	built["roots"] = roots;
	if (ribbons.vertices.empty()) {
		return built;
	}
	finish_arrays(built, p_body, ribbons);
	return built;
}

} // namespace godot

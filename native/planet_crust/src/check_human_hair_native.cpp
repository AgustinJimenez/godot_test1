// HumanBrowsCheck and HumanHairCheck (check_humans_native.h).

#include "check_humans_native.h"

#include "human_brows_native.h"
#include "human_eyes_native.h"
#include "lab_human_tools_native.h"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/geometry3d.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/thread.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <set>
#include <tuple>

using namespace godot;

namespace {

Ref<ArrayMesh> mesh_of(const String &p_path) {
	MeshInstance3D *holder = lab_take_mesh(p_path);
	const Ref<ArrayMesh> mesh = holder != nullptr ? holder->get_mesh() : Ref<Mesh>();
	if (holder != nullptr) {
		memdelete(holder);
	}
	return mesh;
}

template <typename T>
T channel(const Ref<ArrayMesh> &p_mesh, int p_channel, int p_surface = 0) {
	return p_mesh->surface_get_arrays(p_surface)[p_channel];
}

Dictionary with(const Dictionary &p_base, std::initializer_list<std::pair<const char *, Variant>> p_values) {
	Dictionary out = p_base.duplicate();
	for (const auto &value : p_values) {
		out[value.first] = value.second;
	}
	return out;
}

double ms_since(uint64_t p_usec) { return (Time::get_singleton()->get_ticks_usec() - p_usec) / 1000.0; }
uint64_t now_usec() { return Time::get_singleton()->get_ticks_usec(); }

struct Range {
	double low = 1.0e9, high = -1.0e9;
	void add(double p_value) {
		low = MIN(low, p_value);
		high = MAX(high, p_value);
	}
	String mm() const { return vformat("%s..%s", Math::snapped(low * 1e3, 0.1), Math::snapped(high * 1e3, 0.1)); }
};

// The length and width of every hair of ribbons of 4 points (8 vertices a hair).
void ribbon_sizes(const PackedVector3Array &p_vertices, Range &r_length, Range &r_width) {
	for (int64_t h = 0; h + 7 < p_vertices.size(); h += 8) {
		const Vector3 *v = p_vertices.ptr() + h;
		r_length.add(((v[0] + v[1]) * 0.5).distance_to((v[6] + v[7]) * 0.5));
		r_width.add(v[0].distance_to(v[1]));
	}
}

} // namespace

// --- the brows and lashes ---

namespace {

// face extremes, applied (baked) before the brows are grown
std::vector<Dictionary> faces() {
	const Dictionary none;
	return { none, with(none, { { "brow_ridge_more", 1.0 }, { "brows_up", 1.0 }, { "age_old", 1.0 } }), with(none, { { "brow_ridge_less", 1.0 }, { "brows_down", 1.0 }, { "age_young", 1.0 } }),
		with(none, { { "brows_angle_up", 1.0 }, { "head_scale_horiz_incr", 1.0 } }), with(none, { { "brows_angle_down", 1.0 }, { "head_scale_horiz_decr", 1.0 }, { "head_age_young", 1.0 } }) };
}

Ref<ArrayMesh> baked(const Ref<ArrayMesh> &p_mesh, const Dictionary &p_face) {
	PackedStringArray names;
	PackedFloat32Array values;
	const Array keys = p_face.keys();
	for (int64_t i = 0; i < keys.size(); i++) {
		for (int k = 0; k < p_mesh->get_blend_shape_count(); k++) {
			if (String(p_mesh->get_blend_shape_name(k)) == String(keys[i])) {
				names.push_back(keys[i]);
				values.push_back((double)p_face[keys[i]]);
				break;
			}
		}
	}
	return names.is_empty() ? p_mesh : HumanHair::bake_shapes(p_mesh, names, values);
}

} // namespace

LabTask HumanBrowsCheck::play() {
	verdict = "HUMAN_BROWS_CHECK";
	for (const char *gender : { "Male", "Female" }) {
		const Ref<ArrayMesh> body = mesh_of(vformat("res://assets/models/humans/%s_body.glb", String(gender).to_lower()));
		const Ref<ArrayMesh> eyes = HumanEyes::build_for(gender);
		for (const Dictionary &face : faces()) {
			check_brows(gender, body, eyes, face);
		}
		check_lashes(gender, body, eyes);
		check_settings(gender, body, eyes);
	}
	finish();
	co_return;
}

void HumanBrowsCheck::check_brows(const String &p_gender, const Ref<ArrayMesh> &p_body, const Ref<ArrayMesh> &p_eyes, const Dictionary &p_face) {
	const Ref<ArrayMesh> body = baked(p_body, p_face);
	const Ref<HumanHairBody> data = HumanHair::prepare(body);
	const PackedVector3Array eyes = lab_eye_centres(baked(p_eyes, p_face));
	const double midline = (eyes[0].x + eyes[1].x) * 0.5;
	for (const String &style : HumanBrows::style_names()) {
		const Dictionary params = with(HumanBrows::default_params_for(p_gender), { { "eyes", eyes }, { "style", style } });
		const uint64_t started = now_usec();
		const Dictionary built = HumanBrows::build_arrays(data, params);
		const double ms = ms_since(started);
		const String tag = vformat("%s %s %s", p_gender, style, p_face.keys());
		check(built.has("arrays"), vformat("%s: no brows grown", tag));
		if (!built.has("arrays")) {
			continue;
		}
		const int left = built["hairs_left"], right = built["hairs_right"];
		check(left >= 300 && left <= 1200 && right >= 300 && right <= 1200, vformat("%s: hairs per brow %d / %d (300..1200)", tag, left, right));
		check((int)built["vertex_count"] == 8 * (left + right), vformat("%s: %d vertices for %d hairs (8 a hair: 4 points x 2)", tag, built["vertex_count"], left + right));
		check((int)built["missed"] < (left + right) / 10, vformat("%s: %d roots missed the skin", tag, built["missed"]));
		const PackedVector3Array vertices = Array(built["arrays"])[Mesh::ARRAY_VERTEX], roots = built["roots"];
		check(roots.size() == left + right, vformat("%s: %d roots for %d hairs", tag, roots.size(), left + right));
		// every root: its distance from the midline and its height over the eye's centre
		Range x, z;
		for (const Vector3 &root : roots) {
			x.add(Math::abs(root.x - midline));
			z.add(root.y - (root.x > midline ? eyes[0] : eyes[1]).y);
		}
		// the roots of the 8..58 mm extent (scaled by the face, a little leeway for the jitter and the 5% face-size clamp)
		check(x.low >= 0.0075 && x.high <= 0.0675, vformat("%s: roots %.1f..%.1f mm from the midline (8..58, face scale)", tag, x.low * 1e3, x.high * 1e3));
		check(z.low >= 0.0029 && z.high <= 0.0301, vformat("%s: roots %.1f..%.1f mm over the eye centre (3..30)", tag, z.low * 1e3, z.high * 1e3));
		Range length, width;
		ribbon_sizes(vertices, length, width);
		check(length.high <= 0.0221 && length.low >= 0.0020, vformat("%s: hair length %.1f..%.1f mm (2.5..22)", tag, length.low * 1e3, length.high * 1e3));
		check(width.high <= 0.00151 && width.low >= 0.00024, vformat("%s: hair width %.2f..%.2f mm (0.25..1.5)", tag, width.low * 1e3, width.high * 1e3));
		if (!p_face.is_empty()) {
			continue;
		}
		if (style == "thick_arched") { // the roots are on the skin: the body's triangles near each (the hair's own first point is 0.4 mm over it)
			const Array arrays = body->surface_get_arrays(0);
			const PackedVector3Array points = arrays[Mesh::ARRAY_VERTEX];
			const PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
			for (int64_t i = 0; i < roots.size(); i += 25) {
				const Vector3 root = roots[i];
				double best = 1.0e9;
				for (int64_t t = 0; t < indices.size(); t += 3) {
					const Vector3 a = points[indices[t]];
					if (Math::abs(a.x - root.x) > 0.01 || Math::abs(a.y - root.y) > 0.01 || Math::abs(a.z - root.z) > 0.03) {
						continue;
					}
					const Variant hit = Geometry3D::get_singleton()->ray_intersects_triangle(root + Vector3(0, 0, 0.01), Vector3(0, 0, -1), a, points[indices[t + 1]], points[indices[t + 2]]);
					if (hit.get_type() == Variant::VECTOR3) {
						best = MIN(best, (double)Math::abs(Vector3(hit).z - root.z));
					}
				}
				if (best < 1e8) {
					worst_off = MAX(worst_off, best);
				}
			}
			check(worst_off < 0.0005, vformat("%s: a root %.2f mm off the skin (< 0.5)", tag, worst_off * 1e3));
		}
		UtilityFunctions::print("HUMAN_BROWS_CHECK ", tag, " hairs ", left, "+", right, " vertices ", built["vertex_count"], " x ", x.mm(), " z ", z.mm(), " length ", length.mm(), " ms ", Math::snapped(ms, 0.1));
	}
}

// Rows from the neutral body, grown on the face extremes: lashes per eye, 8 vertices a hair, length / width limits, roots on the rim rows.
void HumanBrowsCheck::check_lashes(const String &p_gender, const Ref<ArrayMesh> &p_body, const Ref<ArrayMesh> &p_eyes) {
	const Dictionary file = JSON::parse_string(FileAccess::get_file_as_string(vformat("res://assets/models/humans/%s_lash_rows.json", p_gender.to_lower())));
	const Ref<HumanHairBody> neutral = HumanHair::prepare(p_body);
	const Array rows = file["rows"];
	Array plus, minus;
	for (int64_t i = 0; i < rows.size(); i++) {
		const Array row = rows[i];
		PackedVector3Array points, mirrored;
		for (int64_t k = 0; k < row.size(); k++) {
			const Array q = row[k];
			points.push_back(Vector3((double)q[0], (double)q[1], (double)q[2]));
			mirrored.push_back(Vector3(-(double)q[0], (double)q[1], (double)q[2]));
		}
		plus.append(HumanBrows::bind_points(neutral, points));
		minus.append(HumanBrows::bind_points(neutral, mirrored));
	}
	for (const Dictionary &face : faces()) {
		const Ref<ArrayMesh> body = baked(p_body, face);
		const Dictionary params = with(Dictionary(), { { "eyes", lab_eye_centres(baked(p_eyes, face)) }, { "rows_plus", plus }, { "rows_minus", minus } });
		const uint64_t started = now_usec();
		const Dictionary built = HumanBrows::build_lashes(HumanHair::prepare(body), params);
		const double ms = ms_since(started);
		const String tag = vformat("%s lashes %s", p_gender, face.keys());
		check(built.has("arrays"), vformat("%s: no lashes grown", tag));
		if (!built.has("arrays")) {
			continue;
		}
		const int on_plus = built["hairs_plus"], on_minus = built["hairs_minus"];
		check(on_plus >= 100 && on_plus <= 420 && on_minus >= 100 && on_minus <= 420, vformat("%s: lashes per eye %d / %d (100..420)", tag, on_plus, on_minus));
		check((int)built["hairs_upper"] > (int)built["hairs_lower"], vformat("%s: %d upper against %d lower lashes", tag, built["hairs_upper"], built["hairs_lower"]));
		check((int)built["vertex_count"] == 8 * (int)built["hairs"], vformat("%s: %d vertices for %d lashes", tag, built["vertex_count"], built["hairs"]));
		check((double)built["rim_off"] < 0.0001, vformat("%s: a root %.2f mm off its rim row", tag, (double)built["rim_off"] * 1e3));
		Range length, width;
		ribbon_sizes(Array(built["arrays"])[Mesh::ARRAY_VERTEX], length, width);
		check(length.high <= 0.0141 && length.low >= 0.0019, vformat("%s: lash length %.1f..%.1f mm (2..14)", tag, length.low * 1e3, length.high * 1e3));
		check(width.high <= 0.00061 && width.low >= 0.00007, vformat("%s: lash width %.2f..%.2f mm (0.08..0.6)", tag, width.low * 1e3, width.high * 1e3));
		if (face.is_empty()) {
			UtilityFunctions::print("HUMAN_BROWS_CHECK ", tag, " per eye ", on_plus, "/", on_minus, " upper ", built["hairs_upper"], " lower ", built["hairs_lower"], " length ", length.mm(), " ms ", Math::snapped(ms, 0.1));
		}
	}
}

// Same seed, same brows; the fullness changes the count only; the body's hair shapes are carried; the height slider moves them.
void HumanBrowsCheck::check_settings(const String &p_gender, const Ref<ArrayMesh> &p_body, const Ref<ArrayMesh> &p_eyes) {
	const Ref<HumanHairBody> data = HumanHair::prepare(p_body);
	const Dictionary params = with(HumanBrows::default_params(), { { "eyes", lab_eye_centres(p_eyes) } });
	const auto grow = [&](const char *p_key, const Variant &p_value) { return HumanBrows::build_arrays(data, with(params, { { p_key, p_value } })); };
	const auto points = [](const Dictionary &p_built) { return PackedVector3Array(Array(p_built["arrays"])[Mesh::ARRAY_VERTEX]); };
	const auto mean_height = [&](double p_height) {
		const PackedVector3Array roots = grow("height", p_height)["roots"];
		double sum = 0.0;
		for (const Vector3 &root : roots) {
			sum += root.y;
		}
		return sum / MAX(roots.size(), (int64_t)1);
	};
	const Dictionary full = HumanBrows::build_arrays(data, params);
	check(points(full) == points(HumanBrows::build_arrays(data, params)), vformat("%s: the same seed gave other brows", p_gender));
	check(points(full) != points(grow("seed", 2)), vformat("%s: another seed gave the same brows", p_gender));
	const Dictionary thin = grow("fullness", 0.6);
	check((int)thin["hairs"] < (int)full["hairs"], vformat("%s: fullness 0.6 gave %s hairs (full %s)", p_gender, thin["hairs"], full["hairs"]));
	const int64_t carried = PackedStringArray(full["blend_names"]).size();
	check(carried == data->get_shape_count() && carried > 0, vformat("%s: %d blend shapes for %d body shapes", p_gender, carried, data->get_shape_count()));
	const double raised = mean_height(10.0) - mean_height(-4.0);
	check(raised > 0.010 && raised < 0.0175, vformat("%s: height -4 to +10 mm moved the brows %.1f mm", p_gender, raised * 1e3));
}

// --- the head hair ---

namespace {

constexpr int SURFACE_LIMIT = 4194240; // the simulation draws 65,535 groups of 64 vertices
// The builder sorts every guide's root into a zone; the character faces +Z, so its left is +X.
enum Zone { FRONT, TOP, CROWN, LEFT, RIGHT, BACK, NAPE, ZONE_COUNT };

bool has_surface(const Ref<ArrayMesh> &p_hair) { return p_hair.is_valid() && p_hair->get_surface_count() > 0; }
PackedVector3Array points_of(const Ref<ArrayMesh> &p_hair) { return channel<PackedVector3Array>(p_hair, Mesh::ARRAY_VERTEX); }
int meta_int(const Ref<ArrayMesh> &p_hair, const char *p_name, int p_default = 0) { return p_hair.is_valid() ? (int)p_hair->get_meta(p_name, p_default) : -1; }

// The body's blend shapes the hair keeps: height_, weight_ and muscle_ (the face and age keys are baked into the body the hair is built on).
std::vector<StringName> hair_shapes(const Ref<ArrayMesh> &p_body) {
	std::vector<StringName> out;
	for (int i = 0; i < p_body->get_blend_shape_count(); i++) {
		const String name = p_body->get_blend_shape_name(i);
		if (name.begins_with("height_") || name.begins_with("weight_") || name.begins_with("muscle_")) {
			out.push_back(name);
		}
	}
	return out;
}

double lowest(const PackedVector3Array &p_points) {
	double low = INFINITY;
	for (const Vector3 &p : p_points) {
		low = MIN(low, (double)p.y);
	}
	return low;
}

double highest(const PackedVector3Array &p_points) {
	double high = -INFINITY;
	for (const Vector3 &p : p_points) {
		high = MAX(high, (double)p.y);
	}
	return high;
}

struct Guides {
	std::vector<Vector3> roots[ZONE_COUNT];
	double length[ZONE_COUNT] = {}; // the mean, along the points

	explicit Guides(const Ref<ArrayMesh> &p_hair) {
		if (p_hair.is_null()) {
			return;
		}
		const PackedVector3Array guides = p_hair->get_meta("hair_guides", PackedVector3Array());
		const PackedByteArray zones = p_hair->get_meta("hair_guide_zones", PackedByteArray());
		const int64_t steps = p_hair->get_meta("hair_guide_steps", 0);
		for (int64_t g = 0; g < zones.size(); g++) {
			roots[zones[g]].push_back(guides[g * steps]);
			for (int64_t k = 1; k < steps; k++) {
				length[zones[g]] += guides[g * steps + k].distance_to(guides[g * steps + k - 1]);
			}
		}
		for (int z = 0; z < ZONE_COUNT; z++) {
			length[z] /= MAX((size_t)1, roots[z].size());
		}
	}

	Vector3 mean(Zone p_zone) const {
		Vector3 sum;
		for (const Vector3 &root : roots[p_zone]) {
			sum += root;
		}
		return sum / (real_t)MAX((size_t)1, roots[p_zone].size());
	}
};

// Every surface's vertices, in order (the hair is split into several under the limit of a surface).
PackedVector3Array all_points(const Ref<ArrayMesh> &p_hair) {
	PackedVector3Array out;
	for (int s = 0; p_hair.is_valid() && s < p_hair->get_surface_count(); s++) {
		out.append_array(channel<PackedVector3Array>(p_hair, Mesh::ARRAY_VERTEX, s));
	}
	return out;
}

} // namespace

LabTask HumanHairCheck::play() {
	verdict = "HUMAN_HAIR_CHECK";
	check_body("male");
	check_body("female");
	finish();
	co_return;
}

void HumanHairCheck::check_body(const String &p_gender) {
	const Ref<ArrayMesh> body = mesh_of(vformat("res://assets/models/humans/%s_body.glb", p_gender));
	if (body.is_null()) {
		check(false, vformat("%s: no ArrayMesh in the body", p_gender));
		return;
	}
	const Dictionary params = HumanHair::default_params_for(p_gender);
	const PackedVector3Array body_points = points_of(body);
	const double top = highest(body_points);
	// the default eye_drop is the real drop of the eye landmarks (tools/blender/landmarks, Blender z is up) below the top of the body
	const Dictionary landmarks = JSON::parse_string(FileAccess::get_file_as_string(vformat("res://tools/blender/landmarks/%s_landmarks.json", p_gender)));
	const double eye_height = Array(Dictionary(landmarks["basis"])["eye_l"])[2];
	check(Math::abs((double)params["eye_drop"] - (top - eye_height)) < 0.002, vformat("%s: default eye_drop %.4f but the landmarks say %.4f", p_gender, params["eye_drop"], top - eye_height));
	// the body is read once and kept: the second prepare gives the same object
	const Ref<HumanHairBody> data = HumanHair::prepare(body);
	check(data->is_valid() && data->get_vertex_count() == body_points.size(), vformat("%s: prepare did not read the body", p_gender));
	check(HumanHair::prepare(body) == data, vformat("%s: prepare did not keep the body data", p_gender));
	const int64_t kept = hair_shapes(body).size();
	check(kept == 6 && data->get_shape_count() == kept, vformat("%s: prepare read %d shapes, the body has %d height/weight/muscle shapes", p_gender, data->get_shape_count(), kept));
	const Ref<ArrayMesh> hair = HumanHair::build(body, params);
	if (hair.is_null() || hair->get_surface_count() != 1) {
		check(false, vformat("%s: build returned no surface", p_gender));
		return;
	}
	const PackedVector3Array vertices = points_of(hair);
	check(vertices.size() > 2000, vformat("%s: only %d vertices", p_gender, vertices.size()));
	// the hair is on the head: finite, above the neck, not far above the crown
	bool finite = true;
	for (const Vector3 &v : vertices) {
		finite = finite && v.is_finite();
	}
	const double low = lowest(vertices), high = highest(vertices);
	check(finite, vformat("%s: a vertex is not finite", p_gender));
	check(high < top + 0.12, vformat("%s: hair reaches %.2f above the crown", p_gender, high - top));
	check(low > top - 0.55, vformat("%s: hair reaches %.2f below the crown", p_gender, top - low));
	check_shapes(p_gender, body, hair, top);
	// the three steps give the same hair as build(), and build_arrays touches no engine object (it may run on a worker thread)
	const Dictionary built = HumanHair::build_arrays(data, params);
	check(built.has("arrays") && built.has("blend_arrays") && PackedStringArray(built["blend_names"]).size() == kept, vformat("%s: build_arrays result is incomplete", p_gender));
	const Ref<ArrayMesh> stepped = HumanHair::make_mesh(built);
	check(stepped.is_valid() && points_of(stepped) == vertices, vformat("%s: build_arrays + make_mesh differ from build", p_gender));
	worker_body = data;
	worker_params = params;
	Ref<Thread> thread;
	thread.instantiate();
	thread->start(callable_mp(this, &HumanHairCheck::work));
	const Ref<ArrayMesh> from_worker = HumanHair::make_mesh(thread->wait_to_finish());
	check(from_worker.is_valid() && points_of(from_worker) == vertices, vformat("%s: build_arrays on a worker thread gave other hair", p_gender));
	// the same seed gives the same hair; a longer length hangs lower
	check(points_of(HumanHair::build(body, params)) == vertices, vformat("%s: not deterministic", p_gender));
	const double long_low = lowest(points_of(HumanHair::build(body, with(params, { { "length", 0.3 } }))));
	check(long_low < low - 0.05, vformat("%s: length 0.3 only reaches %.2f lower than 0.12", p_gender, low - long_low));
	check_variants(p_gender, body, params);
	time_builds(p_gender, data, params);
	UtilityFunctions::print(vformat("%s: %d vertices, hair y %.3f .. %.3f (crown %.3f), long hair down to %.3f", p_gender, vertices.size(), low, high, top, long_low));
	check_zones(p_gender, body, params);
}

// The same blend shapes as the body, so the body's sliders move the hair.
void HumanHairCheck::check_shapes(const String &p_gender, const Ref<ArrayMesh> &p_body, const Ref<ArrayMesh> &p_hair, double p_top) {
	const std::vector<StringName> kept = hair_shapes(p_body);
	const int count = p_hair->get_blend_shape_count();
	check(count == (int)kept.size() && count > 0, vformat("%s: %d blend shapes against the body's %d height/weight/muscle shapes", p_gender, count, (int64_t)kept.size()));
	for (int i = 0; i < MIN(count, (int)kept.size()); i++) {
		check(p_hair->get_blend_shape_name(i) == kept[i], vformat("%s: blend shape %d is named %s, the body's is %s", p_gender, i, p_hair->get_blend_shape_name(i), kept[i]));
	}
	// they are NORMALIZED: full positions, and the normals and tangents of the base (a zero normal delta used to pull hair normals backwards)
	check(p_hair->get_blend_shape_mode() == Mesh::BLEND_SHAPE_MODE_NORMALIZED, vformat("%s: hair blend shapes are not NORMALIZED", p_gender));
	const Array arrays = p_hair->surface_get_arrays(0);
	const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX], normals = arrays[Mesh::ARRAY_NORMAL], body_points = points_of(p_body);
	const PackedColorArray colors = arrays[Mesh::ARRAY_COLOR];
	const TypedArray<Array> shapes = p_hair->surface_get_blend_shape_arrays(0), body_shapes = p_body->surface_get_blend_shape_arrays(0);
	const bool body_full = p_body->get_blend_shape_mode() == Mesh::BLEND_SHAPE_MODE_NORMALIZED;
	bool tall = false;
	for (int s = 0; s < shapes.size(); s++) {
		const StringName name = p_hair->get_blend_shape_name(s);
		const PackedVector3Array shape_normals = Array(shapes[s])[Mesh::ARRAY_NORMAL], points = Array(shapes[s])[Mesh::ARRAY_VERTEX];
		double worst = 0.0;
		for (int64_t i = 0; i < shape_normals.size(); i += 11) {
			worst = MAX(worst, (double)(shape_normals[i] - normals[i]).length());
		}
		check(worst < 0.01, vformat("%s: shape %d normals differ from the base by %.3f", p_gender, s, worst));
		if (name == StringName("height_tall")) { // the mesh bounds must contain the body-moved hair (the engine grows them from the shape arrays)
			tall = true;
			const double end = p_hair->get_aabb().get_end().y;
			check(end >= highest(points) - 0.001, vformat("%s: bounds end at %.3f, below the tall-shape hair top %.3f", p_gender, end, highest(points)));
		}
		// the hair follows the head: the scalp cap (blue vertex colour = 1) moves as the body's head (its top 14 cm) does
		double hair_move = 0.0, body_move = 0.0;
		int cap = 0, head = 0, body_index = -1;
		for (int64_t i = 0; i < colors.size(); i++) {
			if (colors[i].b > 0.5) {
				hair_move += points[i].y - vertices[i].y;
				cap++;
			}
		}
		for (int b = 0; b < p_body->get_blend_shape_count(); b++) {
			if (p_body->get_blend_shape_name(b) == name) {
				body_index = b;
			}
		}
		check(body_index >= 0, vformat("%s: the body has no shape %s", p_gender, name));
		if (body_index < 0) {
			continue;
		}
		const PackedVector3Array shaped = Array(body_shapes[body_index])[Mesh::ARRAY_VERTEX];
		for (int64_t i = 0; i < body_points.size(); i++) {
			if (body_points[i].y > p_top - 0.14) {
				body_move += shaped[i].y - (body_full ? body_points[i].y : 0.0);
				head++;
			}
		}
		hair_move /= MAX(cap, 1);
		body_move /= MAX(head, 1);
		check(Math::abs(hair_move - body_move) < 0.02, vformat("%s: shape %d moves the head %.3f m but the hair cap %.3f m", p_gender, s, body_move, hair_move));
	}
	check(tall, vformat("%s: the body has no height_tall shape", p_gender));
}

void HumanHairCheck::check_variants(const String &p_gender, const Ref<ArrayMesh> &p_body, const Dictionary &p_params) {
	const auto build = [&](std::initializer_list<std::pair<const char *, Variant>> p_values) { return HumanHair::build(p_body, with(p_params, p_values)); };
	{ // curly hair keeps each ribbon's side from point to point (a coil used to flip it: crossed quads, flipped normals), and carries the rest place in UV2
		const Array curly = build({ { "curl", 0.9 }, { "volume", 1.3 } })->surface_get_arrays(0);
		const PackedVector3Array normals = curly[Mesh::ARRAY_NORMAL];
		const PackedVector2Array uvs = curly[Mesh::ARRAY_TEX_UV];
		const PackedColorArray colors = curly[Mesh::ARRAY_COLOR];
		int flips = 0, pairs = 0;
		for (int64_t i = 0; i < normals.size() - 2; i++) {
			if (colors[i].b > 0.5 || colors[i + 2].b > 0.5 || uvs[i + 2].y <= uvs[i].y) {
				continue;
			}
			pairs++;
			flips += normals[i].dot(normals[i + 2]) < -0.3;
		}
		check(pairs > 1000 && (double)flips / MAX(pairs, 1) < 0.01, vformat("%s: %d of %d consecutive ribbon points of curly hair face opposite ways", p_gender, flips, pairs));
		check(PackedVector2Array(curly[Mesh::ARRAY_TEX_UV2]).size() == normals.size(), vformat("%s: the hair has no rest-place UV2", p_gender));
	}
	{ // consecutive seeds do not share a shifted stream: the locks of seed 1 and seed 2 start at other places
		const PackedVector3Array one = points_of(build({ { "seed", 1 } })), two = points_of(build({ { "seed", 2 } }));
		const auto place = [](const Vector3 &p_point) {
			const Vector3 at = p_point.snapped(Vector3(0.0005, 0.0005, 0.0005));
			return std::make_tuple(at.x, at.y, at.z);
		};
		std::set<std::tuple<real_t, real_t, real_t>> places;
		for (const Vector3 &v : one) {
			places.insert(place(v));
		}
		int64_t same = 0;
		for (const Vector3 &v : two) {
			same += places.count(place(v));
		}
		check(same < two.size() / 10, vformat("%s: seeds 1 and 2 share %d of %d vertices", p_gender, same, two.size()));
	}
	// side_trim 1 leaves the sides bald without writing locks of no length (no zero normals)
	int zero_normals = 0;
	for (const Vector3 &n : channel<PackedVector3Array>(build({ { "side_trim", 1.0 } }), Mesh::ARRAY_NORMAL)) {
		zero_normals += n.length() < 0.5;
	}
	check(zero_normals == 0, vformat("%s: %d zero normals with side_trim 1", p_gender, zero_normals));
	// a bald head can have a beard (length 0: no head hair and no scalp cap, the beard is still made)
	const Ref<ArrayMesh> beard = build({ { "length", 0.0 }, { "beard", 1.0 }, { "beard_length", 0.03 } });
	check(beard.is_valid() && beard->get_surface_count() == 1, vformat("%s: a bald head with a beard made no mesh", p_gender));
	if (has_surface(beard)) {
		check(points_of(beard).size() > 1000, vformat("%s: a bald head's beard has only %d vertices", p_gender, points_of(beard).size()));
	}
	check(!has_surface(build({ { "length", 0.0 }, { "beard", 0.0 } })), vformat("%s: a bald head without a beard made a mesh", p_gender));
	// a long curly ribbon hair keeps to the 16 points per guide the simulation holds (it asked for 18 and froze in its rest pose)
	const Ref<ArrayMesh> curly_long = build({ { "length", 0.2 }, { "curl", 0.9 }, { "strands", 0 } });
	check(curly_long.is_valid() && curly_long->has_meta("hair_guide_steps"), vformat("%s: the curly hair has no hair_guide_steps meta", p_gender));
	check(meta_int(curly_long, "hair_guide_steps") <= 16, vformat("%s: %d points per guide, the simulation holds 16", p_gender, meta_int(curly_long, "hair_guide_steps")));
	// the vertex budget: an extreme request is built again with fewer hairs instead of coming out bald
	const Ref<ArrayMesh> huge = build({ { "locks", 9000 }, { "strands", 0 }, { "beard", 1.0 }, { "beard_length", 0.1 }, { "curl", 0.5 }, { "length", 0.3 } });
	int huge_count = 0;
	for (int s = 0; huge.is_valid() && s < huge->get_surface_count(); s++) {
		huge_count = MAX(huge_count, (int)huge->surface_get_array_len(s));
	}
	check(huge_count > 0 && huge_count <= SURFACE_LIMIT, vformat("%s: an extreme request made a surface of %d vertices (limit %d a surface)", p_gender, huge_count, SURFACE_LIMIT));
	// waves: the hair is drawn with more points than its guide (a curve through the guide's points), a big mesh is cut into surfaces under the limit, and every
	// drawn point still names a point of its guide (CUSTOM0.y from 0 to steps - 1, fractional between two)
	const Ref<ArrayMesh> wavy = build({ { "length", 0.3 }, { "wave", 0.8 }, { "strands", 40 } });
	const int steps = meta_int(wavy, "hair_guide_steps");
	check(wavy.is_valid() && meta_int(wavy, "hair_render_steps") > steps, vformat("%s: wavy hair is not drawn with more points than its guide", p_gender));
	if (wavy.is_valid()) {
		int64_t fractional = 0, outside = 0, total = 0;
		for (int s = 0; s < wavy->get_surface_count(); s++) {
			const int length = wavy->surface_get_array_len(s);
			check(length <= SURFACE_LIMIT, vformat("%s: a wavy surface has %d vertices (limit %d)", p_gender, length, SURFACE_LIMIT));
			total += length;
			const PackedFloat32Array custom = channel<PackedFloat32Array>(wavy, Mesh::ARRAY_CUSTOM0, s);
			for (int64_t i = 1; i < custom.size(); i += 4) {
				if (custom[i] < -0.001 || custom[i] > steps - 1 + 0.001) {
					outside++;
				} else if (Math::abs(custom[i] - Math::round(custom[i])) > 0.01) {
					fractional++;
				}
			}
		}
		check(outside == 0 && fractional > 0, vformat("%s: wavy hair: %d points outside the guide, %d between guide points", p_gender, outside, fractional));
		UtilityFunctions::print(vformat("HUMAN_HAIR_CHECK %s wavy: %d surfaces, %d vertices, %d points a hair (guide %d)", p_gender, wavy->get_surface_count(), total, meta_int(wavy, "hair_render_steps"), steps));
	}
}

// How long the hair takes to grow (the body is already read, so this is the growing alone).
void HumanHairCheck::time_builds(const String &p_gender, const Ref<HumanHairBody> &p_data, const Dictionary &p_params) {
	const std::pair<const char *, Dictionary> STYLES[] = { { "default", p_params }, { "buzz", with(p_params, { { "length", 0.025 }, { "locks", 2600 } }) },
		{ "curly", with(p_params, { { "curl", 0.9 }, { "volume", 1.3 } }) }, { "long", with(p_params, { { "length", 0.3 } }) } };
	String timings;
	for (const auto &style : STYLES) {
		uint64_t start = now_usec();
		const Dictionary built = HumanHair::build_arrays(p_data, style.second);
		const double grow = ms_since(start);
		start = now_usec();
		HumanHair::make_mesh(built);
		timings += vformat(" %s %.0f+%.0f ms", style.first, grow, ms_since(start));
		check(grow < 1500.0, vformat("%s: %s hair took %.0f ms to grow", p_gender, style.first, grow));
	}
	UtilityFunctions::print(vformat("%s build times (grow + make mesh):%s", p_gender, timings));
	for (double amount : { 0.0, 0.85 }) {
		Dictionary params = with(p_params, { { "beard", amount }, { "beard_length", 0.02 } });
		if (!OS::get_singleton()->get_environment("HAIR_TIMES").is_empty()) {
			params["cover_debug"] = 1.0;
		}
		uint64_t start = now_usec();
		const Dictionary built = HumanHair::build_arrays(p_data, params);
		const double grow = ms_since(start);
		start = now_usec();
		HumanHair::make_mesh(built);
		UtilityFunctions::print(vformat("%s beard %.2f: grow %.0f ms + mesh %.0f ms", p_gender, amount, grow, ms_since(start)));
	}
}

void HumanHairCheck::check_zones(const String &p_gender, const Ref<ArrayMesh> &p_body, const Dictionary &p_params) {
	const Dictionary zoned = with(p_params, { { "length", 0.15 }, { "strands", 8 } });
	const auto zone = [](const char *p_zone, const char *p_key, double p_value) { return with(Dictionary(), { { p_zone, with(Dictionary(), { { p_key, p_value } }) } }); };
	const Ref<ArrayMesh> hair = HumanHair::build(p_body, zoned);
	// (f) a near-bald head with one long zone still grows that zone (the bald test must look at the zones' lengths too)
	const Ref<ArrayMesh> top_only = HumanHair::build(p_body, with(p_params, { { "length", 0.003 }, { "strands", 8 }, { "zones", zone("top", "length", 0.2) } }));
	check(meta_int(top_only, "hair_guide_count") > 50, vformat("%s: zones: a 3 mm head with a 20 cm top grew %d guides", p_gender, meta_int(top_only, "hair_guide_count")));
	const int64_t zone_count = hair.is_valid() ? PackedByteArray(hair->get_meta("hair_guide_zones", PackedByteArray())).size() : 0;
	check(hair.is_valid() && zone_count == meta_int(hair, "hair_guide_count", -1), vformat("%s: zones: %d guide zones for %d guides", p_gender, zone_count, meta_int(hair, "hair_guide_count", -1)));
	const Guides guides(hair);
	for (int z = 0; z < ZONE_COUNT; z++) {
		check(guides.roots[z].size() >= 20, vformat("%s: zones: zone %d has %d guides (want 20+)", p_gender, z, (int64_t)guides.roots[z].size()));
	}
	Range left_x, right_x;
	for (const Vector3 &root : guides.roots[LEFT]) {
		left_x.add(root.x);
	}
	for (const Vector3 &root : guides.roots[RIGHT]) {
		right_x.add(root.x);
	}
	check(left_x.low > 0.02, vformat("%s: zones: a left_side root at x %.3f", p_gender, left_x.low));
	check(right_x.high < -0.02, vformat("%s: zones: a right_side root at x %.3f", p_gender, right_x.high));
	const Vector3 front = guides.mean(FRONT), top = guides.mean(TOP), back = guides.mean(BACK), nape = guides.mean(NAPE);
	check(front.z > top.z && top.z > back.z, vformat("%s: zones: mean z front %.3f, top %.3f, back %.3f (want front > top > back)", p_gender, front.z, top.z, back.z));
	check(nape.y < back.y, vformat("%s: zones: mean y nape %.3f, back %.3f (want nape lower)", p_gender, nape.y, back.y));
	// (a) no zones is the same build as an empty zone list; (e) unknown zone names and keys are ignored
	check(all_points(hair) == all_points(HumanHair::build(p_body, with(zoned, { { "zones", Dictionary() } }))), vformat("%s: zones: an empty zone list changed the build", p_gender));
	Dictionary unknown = zone("nowhere", "curl", 1.0);
	unknown["top"] = with(Dictionary(), { { "bogus", 3.0 } });
	check(all_points(hair) == all_points(HumanHair::build(p_body, with(zoned, { { "zones", unknown } }))), vformat("%s: zones: unknown zone names or keys changed the build", p_gender));
	// (b) amount 0 on the left side: no hair grows there, the right side keeps its hair, the scalp layer fades out over the left side
	const Ref<ArrayMesh> bare = HumanHair::build(p_body, with(zoned, { { "zones", zone("left_side", "amount", 0.0) } }));
	const Guides bare_guides(bare);
	// (only the soft border, ~1.5 cm wide, keeps a little hair: the guides rooted on the left side drop by 90% or more)
	const int left_before = guides.roots[LEFT].size(), left_after = bare_guides.roots[LEFT].size(), right_before = guides.roots[RIGHT].size(), right_after = bare_guides.roots[RIGHT].size();
	check(left_after <= int(0.10 * left_before), vformat("%s: zones: amount 0 on the left side kept %d of its %d guides (want 10%% at most: the soft border)", p_gender, left_after, left_before));
	check(right_after >= int(0.8 * right_before), vformat("%s: zones: the right side went from %d to %d guides when only the left was bare", p_gender, right_before, right_after));
	double alpha = 0.0;
	int cap = 0;
	if (bare.is_valid()) {
		const Array arrays = bare->surface_get_arrays(0);
		const PackedVector3Array points = arrays[Mesh::ARRAY_VERTEX];
		const PackedColorArray colors = arrays[Mesh::ARRAY_COLOR];
		const PackedFloat32Array custom = arrays[Mesh::ARRAY_CUSTOM0];
		for (int64_t i = 0; i < points.size(); i++) {
			if (colors[i].b > 0.9 && (int)Math::round(custom[i * 4 + 2]) == LEFT + 1 && points[i].x > 0.06) {
				alpha += colors[i].a;
				cap++;
			}
		}
	}
	alpha /= MAX(1, cap);
	check(cap > 0 && alpha < 0.1, vformat("%s: zones: the scalp layer over a bare left side has alpha %.2f over %d vertices (want < 0.1)", p_gender, alpha, cap));
	// the skin's dark scalp (hair_scalp_weight, the hair colour under the hair) goes with the hair: over the left side zone it drops by 60% or more
	const PackedFloat32Array plain_weight = hair->get_meta("hair_scalp_weight", PackedFloat32Array());
	const PackedFloat32Array bare_weight = bare.is_valid() ? PackedFloat32Array(bare->get_meta("hair_scalp_weight", PackedFloat32Array())) : PackedFloat32Array();
	const PackedByteArray body_zones = hair->get_meta("hair_body_zones", PackedByteArray());
	double side_plain = 0.0, side_bare = 0.0;
	for (int64_t i = 0; i < MIN(body_zones.size(), MIN(plain_weight.size(), bare_weight.size())); i++) {
		if (body_zones[i] == LEFT && plain_weight[i] > 0.5) {
			side_plain += plain_weight[i];
			side_bare += bare_weight[i];
		}
	}
	check(side_plain > 0.0 && side_bare <= 0.4 * side_plain, vformat("%s: zones: the dark scalp on a bare left side is %.0f%% of normal (want 40%% at most)", p_gender, 100.0 * side_bare / MAX(side_plain, 0.001)));
	// (c) a long top over short hair
	const Guides long_top(HumanHair::build(p_body, with(zoned, { { "length", 0.06 }, { "zones", zone("top", "length", 0.2) } })));
	check(long_top.length[TOP] > 2.0 * long_top.length[BACK], vformat("%s: zones: a long top is %.3f m against the back's %.3f m (want 2x)", p_gender, long_top.length[TOP], long_top.length[BACK]));
	// (d) a wave in one zone draws the hair with more points than its guide
	const Ref<ArrayMesh> wavy = HumanHair::build(p_body, with(zoned, { { "length", 0.25 }, { "zones", zone("back", "wave", 0.8) } }));
	check(wavy.is_valid() && meta_int(wavy, "hair_render_steps") > meta_int(wavy, "hair_guide_steps"), vformat("%s: zones: a wave in one zone is not drawn with extra points", p_gender));
}

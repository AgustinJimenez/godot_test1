#include "mesh_builder_native.h"

#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>

#include <array>
#include <map>
#include <mutex>
#include <unordered_map>
#include <vector>

using namespace godot;

namespace {
const double SMOOTH_ANGLE = 0.5; // cos of the widest angle between faces that still share a smooth normal

struct Icosphere {
	std::vector<Vector3> points;
	std::vector<std::array<int, 3>> faces;
};

std::mutex &ico_lock() {
	static std::mutex lock;
	return lock;
}

// An icosahedron split `level` times (level 1 = 80 facets, 2 = 320).
Icosphere build_icosphere(int p_level) {
	Icosphere sphere;
	const double t = (1.0 + Math::sqrt(5.0)) * 0.5;
	const Vector3 base[12] = {
		Vector3(-1, (real_t)t, 0), Vector3(1, (real_t)t, 0), Vector3(-1, (real_t)-t, 0), Vector3(1, (real_t)-t, 0),
		Vector3(0, -1, (real_t)t), Vector3(0, 1, (real_t)t), Vector3(0, -1, (real_t)-t), Vector3(0, 1, (real_t)-t),
		Vector3((real_t)t, 0, -1), Vector3((real_t)t, 0, 1), Vector3((real_t)-t, 0, -1), Vector3((real_t)-t, 0, 1)
	};
	for (const Vector3 &point : base) {
		sphere.points.push_back(point.normalized());
	}
	sphere.faces = { { 0, 11, 5 }, { 0, 5, 1 }, { 0, 1, 7 }, { 0, 7, 10 }, { 0, 10, 11 }, { 1, 5, 9 },
		{ 5, 11, 4 }, { 11, 10, 2 }, { 10, 7, 6 }, { 7, 1, 8 }, { 3, 9, 4 }, { 3, 4, 2 }, { 3, 2, 6 },
		{ 3, 6, 8 }, { 3, 8, 9 }, { 4, 9, 5 }, { 2, 4, 11 }, { 6, 2, 10 }, { 8, 6, 7 }, { 9, 8, 1 } };
	for (int split = 0; split < p_level; split++) {
		std::map<std::pair<int, int>, int> midpoints;
		std::vector<std::array<int, 3>> next_faces;
		for (const std::array<int, 3> &face : sphere.faces) {
			int mids[3];
			for (int edge = 0; edge < 3; edge++) {
				const int a = face[edge];
				const int b = face[(edge + 1) % 3];
				const std::pair<int, int> key(Math::min(a, b), Math::max(a, b));
				auto found = midpoints.find(key);
				if (found == midpoints.end()) {
					const int index = (int)sphere.points.size();
					midpoints[key] = index;
					sphere.points.push_back(((sphere.points[a] + sphere.points[b]) * 0.5f).normalized());
					mids[edge] = index;
				} else {
					mids[edge] = found->second;
				}
			}
			next_faces.push_back({ face[0], mids[0], mids[2] });
			next_faces.push_back({ face[1], mids[1], mids[0] });
			next_faces.push_back({ face[2], mids[2], mids[1] });
			next_faces.push_back({ mids[0], mids[1], mids[2] });
		}
		sphere.faces = next_faces;
	}
	return sphere;
}

// A copy of the shared icosphere of this level (built once, guarded by a lock: builders run on worker threads).
const Icosphere &icosphere(int p_level) {
	static std::map<int, Icosphere> cache;
	std::lock_guard<std::mutex> guard(ico_lock());
	auto found = cache.find(p_level);
	if (found == cache.end()) {
		found = cache.emplace(p_level, build_icosphere(p_level)).first;
	}
	return found->second; // (std::map nodes never move, so the reference stays valid after the lock is released)
}

double rand_range(const Ref<RandomNumberGenerator> &p_rng, double p_from, double p_to) {
	return p_rng->randf_range(p_from, p_to);
}

Vector3 random_unit(const Ref<RandomNumberGenerator> &p_rng) {
	const double x = rand_range(p_rng, -1.0, 1.0);
	const double y = rand_range(p_rng, -1.0, 1.0);
	const double z = rand_range(p_rng, -1.0, 1.0);
	return Vector3((real_t)x, (real_t)y, (real_t)z).normalized();
}
} // namespace

void MeshBuilder::_bind_methods() {
	BIND_ENUM_CONSTANT(CAP_TOP);
	BIND_ENUM_CONSTANT(CAP_BOTTOM);
	ClassDB::bind_method(D_METHOD("triangle_count"), &MeshBuilder::triangle_count);
	ClassDB::bind_method(D_METHOD("reset"), &MeshBuilder::reset);
	ClassDB::bind_method(D_METHOD("add_tri", "a", "b", "c", "color_a", "color_b", "color_c"), &MeshBuilder::add_tri, DEFVAL(Variant()), DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("add_tri_uv", "a", "b", "c", "color_a", "color_b", "color_c", "uv_a", "uv_b", "uv_c", "leaf_dice"), &MeshBuilder::add_tri_uv, DEFVAL(Vector2()));
	ClassDB::bind_method(D_METHOD("add_quad", "a", "b", "c", "d", "color"), &MeshBuilder::add_quad);
	ClassDB::bind_method(D_METHOD("add_frustum", "base", "height", "r0", "r1", "sides", "color_bottom", "color_top", "rng", "jitter", "caps"), &MeshBuilder::add_frustum, DEFVAL(Ref<RandomNumberGenerator>()), DEFVAL(0.0), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("add_blob", "center", "radius", "color_low", "color_high", "rng", "lumpiness"), &MeshBuilder::add_blob, DEFVAL(0.18));
	ClassDB::bind_method(D_METHOD("add_rock", "center", "radius", "color_low", "color_high", "rng", "cuts"), &MeshBuilder::add_rock, DEFVAL(7));
	ClassDB::bind_method(D_METHOD("add_tri_smooth", "a", "b", "c", "flat", "normals", "smooth"), &MeshBuilder::add_tri_smooth);
	ClassDB::bind_method(D_METHOD("append_smooth", "vertices", "normals", "flat", "smooth_bytes", "material_bytes", "place_bytes", "morph"), &MeshBuilder::append_smooth, DEFVAL(PackedByteArray()), DEFVAL(PackedByteArray()), DEFVAL(PackedFloat32Array()));
	ClassDB::bind_method(D_METHOD("append_water", "vertices", "normals", "colors", "uvs"), &MeshBuilder::append_water, DEFVAL(PackedVector2Array()));
	ClassDB::bind_method(D_METHOD("commit"), &MeshBuilder::commit);
	ClassDB::bind_method(D_METHOD("add_leaf_cards", "center", "radius", "count", "size", "color_low", "color_high", "rng"), &MeshBuilder::add_leaf_cards);
	ClassDB::bind_method(D_METHOD("get_xf"), &MeshBuilder::get_xf);
	ClassDB::bind_method(D_METHOD("set_xf", "value"), &MeshBuilder::set_xf);
	ClassDB::bind_method(D_METHOD("get_leaf_cards"), &MeshBuilder::get_leaf_cards);
	ClassDB::bind_method(D_METHOD("set_leaf_cards", "value"), &MeshBuilder::set_leaf_cards);
	ClassDB::bind_method(D_METHOD("get_detailed"), &MeshBuilder::get_detailed);
	ClassDB::bind_method(D_METHOD("set_detailed", "value"), &MeshBuilder::set_detailed);
	ClassDB::bind_method(D_METHOD("get_leafless"), &MeshBuilder::get_leafless);
	ClassDB::bind_method(D_METHOD("set_leafless", "value"), &MeshBuilder::set_leafless);
	ADD_PROPERTY(PropertyInfo(Variant::TRANSFORM3D, "xf"), "set_xf", "get_xf");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "leaf_cards"), "set_leaf_cards", "get_leaf_cards");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "detailed"), "set_detailed", "get_detailed");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "leafless"), "set_leafless", "get_leafless");
}

// Throws away everything added so far (to build the same thing again with less).
void MeshBuilder::reset() {
	vertices.clear();
	normals.clear();
	colors.clear();
	custom.clear();
	custom1.clear();
	custom2.clear();
	custom3.clear();
	uvs.clear();
	uv2s.clear();
	xf = Transform3D();
}

void MeshBuilder::add_tri(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c, const Color &p_color_a, const Variant &p_color_b, const Variant &p_color_c) {
	const Color color_b = p_color_b.get_type() == Variant::COLOR ? (Color)p_color_b : p_color_a;
	const Color color_c = p_color_c.get_type() == Variant::COLOR ? (Color)p_color_c : p_color_a;
	const Vector3 pa = xf.xform(p_a);
	const Vector3 pb = xf.xform(p_b);
	const Vector3 pc = xf.xform(p_c);
	// the corners come counter clockwise seen from outside; Godot wants clockwise, so b and c swap
	const Vector3 normal = (pb - pa).cross(pc - pa).normalized();
	vertices.push_back(pa);
	vertices.push_back(pc);
	vertices.push_back(pb);
	normals.push_back(normal);
	normals.push_back(normal);
	normals.push_back(normal);
	colors.push_back(p_color_a);
	colors.push_back(color_c);
	colors.push_back(color_b);
}

// A triangle with a UV on each corner (a leaf: x 0..1 across with 0.5 on the midrib, y 0..1 from the stalk to the tip, so the plant shader can draw its
// veins). Others have no UV (0, 0).
void MeshBuilder::add_tri_uv(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c, const Color &p_color_a, const Color &p_color_b, const Color &p_color_c, const Vector2 &p_uv_a, const Vector2 &p_uv_b, const Vector2 &p_uv_c, const Vector2 &p_leaf_dice) {
	add_tri(p_a, p_b, p_c, p_color_a, p_color_b, p_color_c);
	const int64_t before = vertices.size() - 3;
	while (uvs.size() < before) {
		uvs.push_back(Vector2());
		uv2s.push_back(Vector2());
	}
	uvs.push_back(p_uv_a);
	uvs.push_back(p_uv_c); // the same order as the vertices
	uvs.push_back(p_uv_b);
	uv2s.push_back(p_leaf_dice);
	uv2s.push_back(p_leaf_dice);
	uv2s.push_back(p_leaf_dice);
}

// A quad a-b-c-d (counter clockwise seen from the front).
void MeshBuilder::add_quad(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c, const Vector3 &p_d, const Color &p_color) {
	add_tri(p_a, p_b, p_c, p_color);
	add_tri(p_a, p_c, p_d, p_color);
}

// A tapered ring from `base` (radius r0) to the top (radius r1), straight up the local Y axis. `jitter` moves each ring point a little (0 = a clean cone / cylinder).
void MeshBuilder::add_frustum(const Vector3 &p_base, double p_height, double p_r0, double p_r1, int p_sides, const Color &p_color_bottom, const Color &p_color_top, const Ref<RandomNumberGenerator> &p_rng, double p_jitter, int p_caps) {
	int sides = p_sides;
	if (detailed && sides >= 5 && sides < 12) { // already round at 12 sides: no more
		sides *= 2;
	}
	const bool has_rng = p_rng.is_valid();
	std::vector<Vector3> bottom_ring;
	std::vector<Vector3> top_ring;
	for (int index = 0; index < sides; index++) {
		const double angle = Math_TAU * (double)index / (double)sides;
		const double wobble0 = 1.0 + (has_rng ? rand_range(p_rng, -p_jitter, p_jitter) : 0.0);
		const double wobble1 = 1.0 + (has_rng ? rand_range(p_rng, -p_jitter, p_jitter) : 0.0);
		const double lift = has_rng ? rand_range(p_rng, -p_jitter, p_jitter) * p_height * 0.15 : 0.0;
		bottom_ring.push_back(p_base + Vector3((real_t)(Math::cos(angle) * p_r0 * wobble0), 0.0f, (real_t)(Math::sin(angle) * p_r0 * wobble0)));
		top_ring.push_back(p_base + Vector3((real_t)(Math::cos(angle) * p_r1 * wobble1), (real_t)(p_height + lift), (real_t)(Math::sin(angle) * p_r1 * wobble1)));
	}
	const Vector3 apex = p_base + Vector3(0.0f, (real_t)p_height, 0.0f);
	for (int index = 0; index < sides; index++) {
		const int next = (index + 1) % sides;
		if (p_r1 <= 0.0001) {
			add_tri(bottom_ring[index], apex, bottom_ring[next], p_color_bottom, p_color_top, p_color_bottom);
		} else {
			add_tri(bottom_ring[index], top_ring[index], bottom_ring[next], p_color_bottom, p_color_top, p_color_bottom);
			add_tri(bottom_ring[next], top_ring[index], top_ring[next], p_color_bottom, p_color_top, p_color_top);
		}
		if ((p_caps & CAP_TOP) && p_r1 > 0.0001) {
			add_tri(apex, top_ring[next], top_ring[index], p_color_top);
		}
		if (p_caps & CAP_BOTTOM) {
			add_tri(p_base, bottom_ring[next], bottom_ring[index], p_color_bottom);
		}
	}
}

// A lumpy ball: an icosahedron split once (80 facets), each point pushed in or out.
void MeshBuilder::add_blob(const Vector3 &p_center, const Vector3 &p_radius, const Color &p_color_low, const Color &p_color_high, const Ref<RandomNumberGenerator> &p_rng, double p_lumpiness) {
	const int level = detailed ? 2 : 1;
	const Icosphere &sphere = icosphere(level);
	struct Wave {
		Vector3 axis;
		double frequency;
		double phase;
		double amplitude;
	};
	std::vector<Wave> waves; // detailed: a few smooth bulges instead of per-point noise
	if (detailed) {
		for (int wave = 0; wave < 5; wave++) {
			Wave made;
			made.axis = random_unit(p_rng);
			made.frequency = rand_range(p_rng, 1.5, 4.5);
			made.phase = p_rng->randf() * Math_TAU;
			made.amplitude = rand_range(p_rng, 0.4, 1.0) * p_lumpiness;
			waves.push_back(made);
		}
	}
	std::vector<Vector3> moved;
	moved.reserve(sphere.points.size());
	for (const Vector3 &unit : sphere.points) {
		double bulge = 0.0;
		for (const Wave &wave : waves) {
			bulge += wave.amplitude * Math::sin((double)unit.dot(wave.axis) * wave.frequency + wave.phase);
		}
		double factor;
		if (detailed) {
			factor = bulge + rand_range(p_rng, -p_lumpiness, p_lumpiness) * 0.12;
		} else {
			factor = rand_range(p_rng, -p_lumpiness, p_lumpiness);
		}
		moved.push_back(unit * (real_t)(1.0 + factor));
	}
	for (const std::array<int, 3> &face : sphere.faces) {
		Vector3 corners[3];
		Color face_colors[3];
		for (int index = 0; index < 3; index++) {
			const Vector3 local = moved[face[index]];
			corners[index] = p_center + local * p_radius;
			face_colors[index] = p_color_low.lerp(p_color_high, CLAMP(local.y * 0.5f + 0.5f, 0.0f, 1.0f));
		}
		add_tri(corners[0], corners[1], corners[2], face_colors[0], face_colors[1], face_colors[2]);
	}
}

// A boulder: the lumpy ball cut by flat planes (like a rock that broke along its joints), so it has faces and edges instead of a smooth bulge, and darker at
// the foot, lighter on top, with bands of slightly different stone up its sides. `cuts` planes of a random lean, each at its own depth.
void MeshBuilder::add_rock(const Vector3 &p_center, const Vector3 &p_radius, const Color &p_color_low, const Color &p_color_high, const Ref<RandomNumberGenerator> &p_rng, int p_cuts) {
	const int level = detailed ? 3 : 2;
	const Icosphere &sphere = icosphere(level);
	struct Plane4 {
		Vector3 normal;
		double depth;
	};
	std::vector<Plane4> planes;
	for (int cut = 0; cut < p_cuts; cut++) {
		const double x = rand_range(p_rng, -1.0, 1.0);
		const double y = rand_range(p_rng, -0.5, 0.8);
		const double z = rand_range(p_rng, -1.0, 1.0);
		const Vector3 normal = Vector3((real_t)x, (real_t)y, (real_t)z).normalized();
		planes.push_back({ normal, rand_range(p_rng, 0.74, 0.95) });
	}
	struct Bulge {
		Vector3 axis;
		double frequency;
		double phase;
	};
	std::vector<Bulge> bulges;
	for (int wave = 0; wave < 3; wave++) {
		Bulge made;
		made.axis = random_unit(p_rng);
		made.frequency = rand_range(p_rng, 1.2, 3.0);
		made.phase = p_rng->randf() * Math_TAU;
		bulges.push_back(made);
	}
	const double phase = p_rng->randf() * Math_TAU;
	std::vector<Vector3> moved;
	moved.reserve(sphere.points.size());
	for (const Vector3 &unit : sphere.points) {
		double reach = 1.0;
		for (const Plane4 &plane : planes) {
			const double facing = unit.dot(plane.normal);
			if (facing > 0.01) {
				reach = Math::min(reach, plane.depth / facing); // the plane cuts the ball off here
			}
		}
		for (const Bulge &wave : bulges) {
			reach *= 1.0 + 0.05 * Math::sin((double)unit.dot(wave.axis) * wave.frequency + wave.phase);
		}
		moved.push_back(unit * (real_t)(reach * (1.0 + rand_range(p_rng, -0.012, 0.012))));
	}
	for (const std::array<int, 3> &face : sphere.faces) {
		Vector3 corners[3];
		Color face_colors[3];
		for (int index = 0; index < 3; index++) {
			const Vector3 local = moved[face[index]];
			corners[index] = p_center + local * p_radius;
			const double band = 0.5 + 0.5 * Math::sin((double)local.y * 9.0 + (double)local.x * 3.0 + phase);
			face_colors[index] = p_color_low.lerp(p_color_high, CLAMP(local.y * 0.5f + 0.5f, 0.0f, 1.0f)) * (real_t)(0.93 + 0.1 * band);
		}
		// the UV only marks it as stone for the plant shader (it draws its own grain, cracks and strata)
		add_tri_uv(corners[0], corners[1], corners[2], face_colors[0], face_colors[1], face_colors[2], Vector2(-0.25f, 0.0f), Vector2(-0.25f, 0.0f), Vector2(-0.25f, 0.0f));
	}
}

// A terrain triangle: flat colour for the low-poly look, smooth normals and colours for the realistic one (the ground shader picks). Corners counter clockwise
// seen from outside.
void MeshBuilder::add_tri_smooth(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c, const Color &p_flat, const Array &p_normals, const Array &p_smooth) {
	vertices.push_back(xf.xform(p_a));
	vertices.push_back(xf.xform(p_c));
	vertices.push_back(xf.xform(p_b));
	normals.push_back((Vector3)p_normals[0]);
	normals.push_back((Vector3)p_normals[2]);
	normals.push_back((Vector3)p_normals[1]);
	colors.push_back(p_flat);
	colors.push_back(p_flat);
	colors.push_back(p_flat);
	for (const int index : { 0, 2, 1 }) {
		const Color color = p_smooth[index];
		custom.push_back((uint8_t)(int)(color.r * 255.0f));
		custom.push_back((uint8_t)(int)(color.g * 255.0f));
		custom.push_back((uint8_t)(int)(color.b * 255.0f));
		custom.push_back(255);
	}
}

void MeshBuilder::add_tri_smooth_n(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c, const Color &p_flat, const Vector3 *p_normals, const Color *p_smooth) {
	vertices.push_back(xf.xform(p_a));
	vertices.push_back(xf.xform(p_c));
	vertices.push_back(xf.xform(p_b));
	normals.push_back(p_normals[0]);
	normals.push_back(p_normals[2]);
	normals.push_back(p_normals[1]);
	colors.push_back(p_flat);
	colors.push_back(p_flat);
	colors.push_back(p_flat);
	for (const int index : { 0, 2, 1 }) {
		const Color color = p_smooth[index];
		custom.push_back((uint8_t)(int)(color.r * 255.0f));
		custom.push_back((uint8_t)(int)(color.g * 255.0f));
		custom.push_back((uint8_t)(int)(color.b * 255.0f));
		custom.push_back(255);
	}
}

// Adds smooth terrain triangles that were made elsewhere (native code), the arrays being what `add_tri_smooth` would have appended: three vertices a triangle,
// the flat colour and the smooth colour bytes.
void MeshBuilder::append_smooth(const PackedVector3Array &p_vertices, const PackedVector3Array &p_normals, const PackedColorArray &p_flat, const PackedByteArray &p_smooth_bytes, const PackedByteArray &p_material_bytes, const PackedByteArray &p_place_bytes, const PackedFloat32Array &p_morph) {
	vertices.append_array(p_vertices);
	normals.append_array(p_normals);
	colors.append_array(p_flat);
	custom.append_array(p_smooth_bytes);
	custom1.append_array(p_material_bytes);
	custom2.append_array(p_place_bytes);
	custom3.append_array(p_morph);
}

// Water triangles calculated natively. Keep the same normal smoothing and UV layout as add_tri_uv.
void MeshBuilder::append_water(const PackedVector3Array &p_vertices, const PackedVector3Array &p_normals, const PackedColorArray &p_colors, const PackedVector2Array &p_uvs) {
	vertices.append_array(p_vertices);
	normals.append_array(p_normals);
	colors.append_array(p_colors);
	if (p_uvs.size() != 0) {
		uvs.append_array(p_uvs);
		uv2s.resize(uvs.size());
	}
}

Ref<ArrayMesh> MeshBuilder::commit() {
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	if (vertices.size() == 0) {
		return mesh;
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_NORMAL] = custom.size() != 0 ? normals : smoothed_normals();
	arrays[Mesh::ARRAY_COLOR] = colors;
	if (uvs.size() != 0) {
		while (uvs.size() < vertices.size()) {
			uvs.push_back(Vector2());
			uv2s.push_back(Vector2());
		}
		arrays[Mesh::ARRAY_TEX_UV] = uvs;
		arrays[Mesh::ARRAY_TEX_UV2] = uv2s;
	}
	uint64_t flags = 0;
	if (custom.size() != 0) {
		arrays[Mesh::ARRAY_CUSTOM0] = custom;
		flags = (uint64_t)Mesh::ARRAY_CUSTOM_RGBA8_UNORM << Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT;
		if (custom1.size() == custom.size()) {
			arrays[Mesh::ARRAY_CUSTOM1] = custom1;
			flags |= (uint64_t)Mesh::ARRAY_CUSTOM_RGBA8_UNORM << Mesh::ARRAY_FORMAT_CUSTOM1_SHIFT;
			if (custom2.size() == custom.size()) {
				arrays[Mesh::ARRAY_CUSTOM2] = custom2;
				flags |= (uint64_t)Mesh::ARRAY_CUSTOM_RGBA8_UNORM << Mesh::ARRAY_FORMAT_CUSTOM2_SHIFT;
				if (custom3.size() * 4 == custom.size()) {
					arrays[Mesh::ARRAY_CUSTOM3] = custom3;
					flags |= (uint64_t)Mesh::ARRAY_CUSTOM_R_FLOAT << Mesh::ARRAY_FORMAT_CUSTOM3_SHIFT;
				}
			}
		}
	}
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays, Array(), Dictionary(), flags);
	return mesh;
}

// The vertex normals for the smooth (realistic) look: at every point, the average of the faces that meet there and lean within about 60 degrees of this face, so
// round things (canopies, rocks, trunks) shade round while sharp edges (a box, a roof ridge) stay sharp.
PackedVector3Array MeshBuilder::smoothed_normals() const {
	struct Key {
		int64_t x, y, z;
		bool operator==(const Key &o) const { return x == o.x && y == o.y && z == o.z; }
	};
	struct KeyHash {
		size_t operator()(const Key &k) const {
			return (size_t)(k.x * 73856093LL) ^ (size_t)(k.y * 19349663LL) ^ (size_t)(k.z * 83492791LL);
		}
	};
	const int64_t count = vertices.size();
	std::unordered_map<Key, std::vector<Vector3>, KeyHash> sums;
	sums.reserve((size_t)count);
	std::vector<Key> keys((size_t)count);
	for (int64_t index = 0; index < count; index++) {
		const Vector3 scaled = vertices[index] * 100.0f;
		const Key key = { (int64_t)Math::round(scaled.x), (int64_t)Math::round(scaled.y), (int64_t)Math::round(scaled.z) };
		keys[(size_t)index] = key;
		sums[key].push_back(normals[index]);
	}
	PackedVector3Array smooth;
	smooth.resize(count);
	for (int64_t index = 0; index < count; index++) {
		Vector3 total;
		for (const Vector3 &other : sums[keys[(size_t)index]]) {
			if ((double)other.dot(normals[index]) > SMOOTH_ANGLE) {
				total += other;
			}
		}
		smooth[index] = total.length_squared() > 0.0001f ? total.normalized() : normals[index];
	}
	return smooth;
}

// Leaf cards over a canopy: `count` small diamonds standing on the surface of an ellipsoid, each tilted a little off the surface and turned at random, so the
// silhouette breaks into leaves.
void MeshBuilder::add_leaf_cards(const Vector3 &p_center, const Vector3 &p_radius, int p_count, double p_size, const Color &p_color_low, const Color &p_color_high, const Ref<RandomNumberGenerator> &p_rng) {
	for (int card = 0; card < p_count; card++) {
		const double nx = rand_range(p_rng, -1.0, 1.0);
		const double ny = rand_range(p_rng, -0.6, 1.0);
		const double nz = rand_range(p_rng, -1.0, 1.0);
		const Vector3 normal = Vector3((real_t)nx, (real_t)ny, (real_t)nz).normalized();
		const Vector3 at = p_center + normal * p_radius * 1.02f;
		const Vector3 side = normal.cross(Math::abs(normal.y) < 0.95f ? Vector3(0, 1, 0) : Vector3(1, 0, 0)).normalized();
		const Vector3 up = side.cross(normal);
		const double roll = p_rng->randf() * Math_TAU;
		const Vector3 along = (side * (real_t)Math::cos(roll) + up * (real_t)Math::sin(roll)) * (real_t)p_size;
		const Vector3 across = normal.cross(along).normalized() * (real_t)p_size * 0.55f;
		const Vector3 tilt = normal * (real_t)p_size * (real_t)rand_range(p_rng, 0.0, 0.5);
		const Vector3 base = at - along * 0.5f;
		const Vector3 tip = at + along * 0.5f + tilt;
		const Vector3 mid = at + tilt * 0.4f;
		const double blend = CLAMP((double)normal.y * 0.5 + 0.5, 0.0, 1.0);
		const Color color = p_color_low.lerp(p_color_high, (real_t)blend);
		add_tri(base, mid - across, mid + across, color.darkened(0.1f), color, color);
		add_tri(mid - across, tip, mid + across, color, color.lightened(0.08f), color);
	}
}

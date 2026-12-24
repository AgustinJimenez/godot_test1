// Our head hair drawn by the TressFX add-on (lab_human_tools_native.h).

#include "lab_human_tools_native.h"

#include <godot_cpp/classes/class_db_singleton.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/torus_mesh.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <map>
#include <vector>

namespace godot::lab_tressfx {

namespace {

constexpr int VERTS_PER_STRAND = 16;
constexpr int HEADER = 160; // the bytes of a .tfx header
const char *const TFX_PATH = "user://lab_hair.tfx";
const char *const SHADER_PATH = "res://addons/tressfx/shaders/tressfx_strand.gdshader";
// The add-on's ponytail demo stays where it was cloned: the hair is only scaled and moved so its roots cover our head's.
const char *const LIB_DIR = "E:/Temp/claude/bb8b0ebc32cdb738/82360aae-586d-447d-b130-891b49e0b503/scratchpad/tressfx/repo/addons/tressfx/demo/ponytail/";

double option(const char *p_name, double p_default) { return (double)options().get(p_name, p_default); }

Node3D *make(const char *p_class) { return Object::cast_to<Node3D>((Object *)ClassDBSingleton::get_singleton()->instantiate(p_class)); }

Array colliders(Node3D *p_collider) {
	Array out;
	if (option("nocollider", 0.0) <= 0.5) {
		out.append(p_collider);
	}
	return out;
}

Node3D *add_collider(Node3D *p_holder, const Ref<ArrayMesh> &p_mesh) {
	Node3D *collider = make("TressFXCollisionMesh");
	collider->set("mesh", p_mesh);
	collider->set("num_cells_x", 100);
	p_holder->add_child(collider);
	return collider;
}

// A point of every strand of a .tfx file (file units).
PackedVector3Array tfx_points(const String &p_path, int p_vertex = 0) {
	PackedVector3Array out;
	const PackedByteArray bytes = FileAccess::get_file_as_bytes(p_path);
	if (bytes.size() < HEADER) {
		return out;
	}
	const int64_t strands = bytes.decode_u32(4), verts = bytes.decode_u32(8), offset = bytes.decode_u32(12);
	for (int64_t i = 0; i < strands; i++) {
		const int64_t at = offset + 16 * (i * verts + CLAMP((int64_t)p_vertex, (int64_t)0, verts - 1));
		out.push_back(Vector3(bytes.decode_float(at), bytes.decode_float(at + 4), bytes.decode_float(at + 8)));
	}
	return out;
}

// Extra strands for the back of the head: some of the library hair's own strands (rooted on the front and top), turned half a turn about the head's vertical
// axis, so the bangs become hair over the nape. Written as a second .tfx (file units; the axis is in world metres and converted with the fit).
int write_fill(const String &p_head, const String &p_out, double p_scale, const Vector3 &p_position, double p_axis_x, double p_axis_z, int p_every, double p_y_max) {
	const PackedByteArray bytes = FileAccess::get_file_as_bytes(p_head);
	if (bytes.size() < HEADER) {
		return 0;
	}
	const int64_t strands = bytes.decode_u32(4), verts = bytes.decode_u32(8), offset = bytes.decode_u32(12);
	const double ax = (p_axis_x - p_position.x) / p_scale, az = (p_axis_z - p_position.z) / p_scale;
	PackedByteArray body;
	int picked = 0;
	for (int64_t i = 0; i < strands; i++) {
		const int64_t at = offset + 16 * i * verts;
		const Vector3 root = Vector3(bytes.decode_float(at), bytes.decode_float(at + 4), bytes.decode_float(at + 8)) * (real_t)p_scale + p_position;
		// front and top strands that start above the ears (the top strands, turned, would puff the back of the head up past the skull)
		if (root.z < p_axis_z + 0.02 || root.y < 1.60 || root.y > p_y_max || ++picked % p_every != 0) {
			continue;
		}
		PackedByteArray chunk;
		chunk.resize(16 * verts);
		for (int64_t v = 0; v < verts; v++) {
			const int64_t from = at + 16 * v;
			chunk.encode_float(16 * v, 2.0 * ax - bytes.decode_float(from));
			chunk.encode_float(16 * v + 4, bytes.decode_float(from + 4));
			chunk.encode_float(16 * v + 8, 2.0 * az - bytes.decode_float(from + 8));
			chunk.encode_float(16 * v + 12, bytes.decode_float(from + 12));
		}
		body.append_array(chunk);
	}
	const int kept = body.size() / (16 * verts);
	const Ref<FileAccess> file = kept > 0 ? FileAccess::open(p_out, FileAccess::WRITE) : Ref<FileAccess>();
	if (file.is_null()) {
		return 0;
	}
	PackedByteArray out = bytes.slice(0, HEADER);
	out.encode_u32(4, kept);
	out.append_array(body);
	file->store_buffer(out);
	return kept;
}

AABB bounds_of(const PackedVector3Array &p_points) {
	AABB box(p_points[0], Vector3());
	for (const Vector3 &p : p_points) {
		box.expand_to(p);
	}
	return box;
}

// One of the demo's hairs with the demo's own settings (ponytail.tscn). The fibre radius and the spread follow the scale of the fit: the demo head is about
// three times a real one.
Node3D *library_hair(const String &p_path, double p_scale, const Vector3 &p_position, Node3D *p_collider) {
	Node3D *hair = make("TressFXHair");
	hair->set("tfx_path", p_path);
	hair->set("import_scale", p_scale);
	hair->set("position", p_position);
	hair->set("num_follow_hairs", 12);
	hair->set("follow_radius", 0.012 * p_scale / 0.01);
	hair->set("tip_separation", 1.0);
	hair->set("local_stiffness", 0.4);
	hair->set("global_stiffness", 0.3);
	hair->set("global_range", 0.4);
	hair->set("length_iterations", 3);
	hair->set("damping", 0.2);
	hair->set("gravity", 1.0);
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(ResourceLoader::get_singleton()->load(SHADER_PATH));
	const std::pair<const char *, Variant> VALUES[] = { { "base_color", Color(0.36, 0.11, 0.04) }, { "tip_color", Color(0.62, 0.28, 0.1) }, { "tip_percentage", 0.3 },
		{ "fiber_radius", 0.0012 * p_scale / 0.01 }, { "fiber_ratio", 0.3 }, { "k_diffuse", 0.35 }, { "k_spec1", 0.06 }, { "spec_exp1", 40.0 }, { "k_spec2", 0.25 },
		{ "spec_exp2", 14.0 }, { "root_shadow", 0.3 }, { "color_variation", 0.3 }, { "tip_fade", 0.25 } };
	for (const auto &value : VALUES) {
		material->set_shader_parameter(value.first, value.second);
	}
	hair->set("material", material);
	hair->set("collision_meshes", colliders(p_collider));
	return hair;
}

// The demo character wears a white hair tie where the ponytail leaves the head: without it the tail starts as a bare flat end. The tail is a flat sheet of
// strands, so the tie is an oval ring a few points down it.
void add_tie(Node3D *p_holder, const String &p_tail, double p_scale, const Vector3 &p_position) {
	const PackedVector3Array here = tfx_points(p_tail, 4), after = tfx_points(p_tail, 6);
	if (here.is_empty() || after.is_empty()) {
		return;
	}
	std::vector<float> xs, zs;
	Vector3 centre, centre_after;
	for (const Vector3 &p : here) {
		xs.push_back(p.x);
		zs.push_back(p.z);
		centre += p;
	}
	for (const Vector3 &p : after) {
		centre_after += p;
	}
	centre /= (real_t)here.size();
	centre_after /= (real_t)after.size();
	std::sort(xs.begin(), xs.end());
	std::sort(zs.begin(), zs.end());
	const size_t low = size_t(here.size() * 0.1), high = size_t(here.size() * 0.9);
	const double width = (xs[high] - xs[low]) * p_scale, depth = (zs[high] - zs[low]) * p_scale;
	const double radius = MAX(width * 0.5 * 1.1, 0.01);
	Ref<TorusMesh> ring;
	ring.instantiate();
	ring->set_inner_radius(radius);
	ring->set_outer_radius(radius + 0.004);
	ring->set_rings(24);
	ring->set_ring_segments(8);
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_albedo(Color(0.92, 0.92, 0.9));
	material->set_roughness(0.5);
	MeshInstance3D *tie = memnew(MeshInstance3D);
	tie->set_mesh(ring);
	tie->set_material_override(material);
	p_holder->add_child(tie);
	tie->set_position(centre * (real_t)p_scale + p_position);
	const Vector3 axis_y = ((centre_after - centre) * (real_t)p_scale).normalized();
	const Vector3 axis_x = axis_y.cross(Vector3(0, 0, -1)).normalized();
	tie->set_basis(Basis(axis_x, axis_y, axis_x.cross(axis_y).normalized()));
	UtilityFunctions::print("TRESSFX hair tie ", tie->get_position(), " width ", width, " depth ", depth);
}

} // namespace

Dictionary &options() {
	static Dictionary *made = new Dictionary(); // (never freed: the library may outlive the engine's own objects)
	return *made;
}

bool available() {
	ClassDBSingleton *db = ClassDBSingleton::get_singleton();
	return db->class_exists("TressFXHair") && db->class_exists("TressFXCollisionMesh");
}

int write_tfx(const Ref<ArrayMesh> &p_hair, const String &p_path) {
	const PackedVector3Array guides = p_hair->get_meta("hair_guides", PackedVector3Array());
	const int64_t count = p_hair->get_meta("hair_guide_count", 0), steps = p_hair->get_meta("hair_guide_steps", 0);
	if (count <= 0 || steps < 2 || guides.size() != count * steps) {
		return 0;
	}
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	if (file.is_null()) {
		return 0;
	}
	// 1 = evenly spaced points along a strand; higher = more near the root. The first two points are pinned straight, so evenly spaced points would leave the
	// first centimetres of a short hair unbent.
	const double density = option("root_density", 2.5);
	file->store_float(4.0); // version
	file->store_32(count);
	file->store_32(VERTS_PER_STRAND);
	file->store_32(HEADER); // offset of the vertices
	file->store_32(0); // offset of the strand UVs (none)
	for (int i = 0; i < 35; i++) {
		file->store_32(0); // reserved, up to the end of the header
	}
	std::vector<float> along(steps);
	for (int64_t g = 0; g < count; g++) {
		const int64_t base = g * steps;
		double total = 0.0;
		for (int64_t k = 1; k < steps; k++) {
			total += guides[base + k].distance_to(guides[base + k - 1]);
			along[k] = total;
		}
		int64_t segment = 1;
		for (int v = 0; v < VERTS_PER_STRAND; v++) {
			const double target = total * Math::pow((double)v / (VERTS_PER_STRAND - 1), density);
			while (segment < steps - 1 && along[segment] < target) {
				segment++;
			}
			const double span = along[segment] - along[segment - 1];
			const double t = span > 1e-9 ? (target - along[segment - 1]) / span : 0.0;
			const Vector3 p = guides[base + segment - 1].lerp(guides[base + segment], CLAMP(t, 0.0, 1.0));
			file->store_float(p.x);
			file->store_float(p.y);
			file->store_float(p.z);
			file->store_float(v < 2 ? 0.0 : 1.0); // the first two points are pinned to the scalp
		}
	}
	return count;
}

// (the whole body would make the distance field too coarse; p_shrink is about the head's axis)
Ref<ArrayMesh> head_mesh(const Ref<ArrayMesh> &p_body, double p_below_top, double p_shrink, double p_centre_z) {
	const Array arrays = p_body->surface_get_arrays(0);
	const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
	const PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
	double top = -INFINITY;
	for (const Vector3 &v : vertices) {
		top = MAX(top, (double)v.y);
	}
	std::map<int, int> remap;
	PackedVector3Array out_vertices;
	PackedInt32Array out_indices;
	const double floor = top - p_below_top;
	for (int64_t t = 0; t < indices.size(); t += 3) {
		if (vertices[indices[t]].y < floor || vertices[indices[t + 1]].y < floor || vertices[indices[t + 2]].y < floor) {
			continue;
		}
		for (int k = 0; k < 3; k++) {
			const int index = indices[t + k];
			if (remap.emplace(index, (int)out_vertices.size()).second) {
				const Vector3 v = vertices[index];
				out_vertices.push_back(Vector3(v.x * p_shrink, v.y, p_centre_z + (v.z - p_centre_z) * p_shrink));
			}
			out_indices.push_back(remap[index]);
		}
	}
	Array out;
	out.resize(Mesh::ARRAY_MAX);
	out[Mesh::ARRAY_VERTEX] = out_vertices;
	out[Mesh::ARRAY_INDEX] = out_indices;
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, out);
	return mesh;
}

Node3D *attach(Node3D *p_parent, const Ref<ArrayMesh> &p_hair, const Ref<ArrayMesh> &p_body, const Color &p_colour) {
	if (!available()) {
		UtilityFunctions::push_warning("TressFX addon not loaded (res://addons/tressfx)");
		return nullptr;
	}
	if (write_tfx(p_hair, TFX_PATH) <= 0) {
		return nullptr;
	}
	Node3D *holder = memnew(Node3D);
	holder->set_name("TressFXHolder");
	p_parent->add_child(holder);
	Node3D *collider = add_collider(holder, head_mesh(p_body, 0.36));
	Node3D *hair = make("TressFXHair");
	hair->set("tfx_path", ProjectSettings::get_singleton()->globalize_path(TFX_PATH));
	hair->set("num_follow_hairs", 15);
	hair->set("follow_radius", 0.004);
	// our guides already carry the style (they drape from the root): hold the whole strand to it, so short hair bends at the root and lies on the head
	hair->set("global_range", 1.0);
	hair->set("global_stiffness", 0.9);
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(ResourceLoader::get_singleton()->load(SHADER_PATH));
	material->set_shader_parameter("base_color", p_colour.lightened(0.15));
	material->set_shader_parameter("fiber_radius", 0.0003);
	hair->set("material", material);
	hair->set("collision_meshes", colliders(collider));
	static const PackedStringArray OURS = String("root_density,nocollider,showours,shrink,fill,fill_every,fill_ymax,tail_forward,tail_up").split(",");
	const Array keys = options().keys();
	for (int64_t i = 0; i < keys.size(); i++) {
		const String key = keys[i];
		if (OURS.has(key)) {
			continue;
		}
		if (key.begins_with("mat_")) {
			material->set_shader_parameter(key.trim_prefix("mat_"), options()[key]);
		} else {
			hair->set(key, options()[key]);
		}
	}
	holder->add_child(hair);
	return holder;
}

Node3D *attach_library(Node3D *p_parent, const Ref<ArrayMesh> &p_hair, const Ref<ArrayMesh> &p_body) {
	if (!available()) {
		UtilityFunctions::push_warning("TressFX addon not loaded (res://addons/tressfx)");
		return nullptr;
	}
	const String folder = LIB_DIR;
	const String head_path = folder + String("ponytail_hair_head.tfx"), tail_path = folder + String("ponytail_hair_tail.tfx");
	const PackedVector3Array theirs = tfx_points(head_path);
	const PackedVector3Array guides = p_hair->get_meta("hair_guides", PackedVector3Array());
	const int64_t steps = p_hair->get_meta("hair_guide_steps", 0);
	if (theirs.is_empty() || guides.is_empty() || steps < 2) {
		return nullptr;
	}
	// fit: the roots of their hair onto the roots of ours (same size and place)
	PackedVector3Array ours;
	for (int64_t g = 0; g < guides.size(); g += steps) {
		ours.push_back(guides[g]);
	}
	const AABB their_box = bounds_of(theirs), our_box = bounds_of(ours);
	const double scale = 0.5 * (our_box.size.x / MAX((double)their_box.size.x, 1e-6) + our_box.size.y / MAX((double)their_box.size.y, 1e-6));
	const Vector3 position = our_box.get_center() - their_box.get_center() * (real_t)scale;
	Node3D *holder = memnew(Node3D);
	holder->set_name("TressFXLibraryHolder");
	p_parent->add_child(holder);
	// the demo head is rounder and bigger than ours: some of its roots start inside our head. A collider a little smaller than our head keeps them outside it.
	Node3D *collider = add_collider(holder, head_mesh(p_body, 0.36, option("shrink", 0.86)));
	holder->add_child(library_hair(head_path, scale, position, collider));
	if (option("fill", 0.0) > 0.5) {
		const String fill_path = ProjectSettings::get_singleton()->globalize_path("user://lab_hair_fill.tfx");
		const int kept = write_fill(head_path, fill_path, scale, position, 0.0, 0.045, (int)option("fill_every", 3.0), option("fill_ymax", 1.68));
		if (kept > 0) {
			holder->add_child(library_hair(fill_path, scale, position, collider));
			UtilityFunctions::print("TRESSFX back fill strands: ", kept);
		}
	}
	const Vector3 tail_shift(0.0, option("tail_up", 0.032), option("tail_forward", 0.04));
	Node3D *tail = library_hair(tail_path, scale, position + tail_shift, collider);
	tail->set("vsp_coeff", 0.25);
	tail->set("local_stiffness", 0.35);
	tail->set("global_stiffness", 0.06);
	tail->set("global_range", 0.2);
	tail->set("damping", 0.1);
	tail->set("gravity", 1.5);
	holder->add_child(tail);
	add_tie(holder, tail_path, scale, position + tail_shift);
	UtilityFunctions::print("TRESSFX library hair: scale ", scale, " position ", position, " their roots ", their_box, " ours ", our_box);
	return holder;
}

} // namespace godot::lab_tressfx

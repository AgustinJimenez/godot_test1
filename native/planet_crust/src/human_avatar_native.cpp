#include "human_avatar_native.h"

#include "arm_clearance_native.h"
#include "character_store_native.h"
#include "cloth_setup_native.h"
#include "human_brows_native.h"
#include "human_eyes_native.h"
#include "knee_corrective_native.h"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/geometry_instance3d.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/worker_thread_pool.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <unordered_map>
#include <vector>

using namespace godot;

namespace {
const char *const MALE_GLB = "res://assets/models/humans/male_rigged.glb";
const char *const MALE_RIG = "res://assets/models/humans/male_rig.json";
const char *const FEMALE_GLB = "res://assets/models/humans/female_rigged.glb";
const char *const FEMALE_RIG = "res://assets/models/humans/female_rig.json";
const double DEFAULT_TARGET_HAIRS = 170000;
const double HAIR_VISIBLE_RANGE = 30.0; // m from the camera beyond which the head hair is not drawn
const char *const HEAD_BONE = "mixamorig_Head";
const char *const META_RIG = "human_rig";

// The hair's level of detail in the game: [share of the lab's 170,000 hairs, points cap per hair, width x, beard, wisps x]
struct HairLod {
	double share;
	int points;
	double width;
	bool beard;
	double wisps;
};
const HairLod HAIR_LODS[] = { { 1.0, 16, 1.0, true, 1.0 }, { 0.35, 8, 1.6, true, 0.6 }, { 0.1, 5, 3.0, false, 0.2 } };

const uint32_t SKIN_TONE_HEX[] = { 0xf6ede4, 0xf3e7db, 0xf7ead0, 0xeadaba, 0xd7bd96, 0xa07e56, 0x825c43, 0x604134, 0x3a312a, 0x292420 };
Color skin_tone_at(int p_index) {
	const uint32_t hex = SKIN_TONE_HEX[p_index];
	return Color((float)((hex >> 16) & 0xff) / 255.0f, (float)((hex >> 8) & 0xff) / 255.0f, (float)(hex & 0xff) / 255.0f);
}
const int SKIN_TONE_COUNT = 10;

// the glutes dented when a thigh swung back: smooth_skin averages the weights of the vertices that carry the pelvis or a thigh with their neighbours
const char *const HIP_SMOOTH_BONES[] = { "mixamorig_Hips", "mixamorig_LeftUpLeg", "mixamorig_RightUpLeg" };
const int HIP_SMOOTH_PASSES = 80;
const double HIP_SMOOTH_AMOUNT = 0.5;

const double SHIRT_TRAVEL = 0.05;
const double HEM_BAND = 0.2; // (metres above the lowest vertex of the shirt that keep the full travel)
const double BODY_TRAVEL_SHARE = 0.4;

bool g_build_without_head_hair = false;
int g_saved_hair_lod = 1;
int64_t g_lap_start = 0;
int64_t g_lap_last = 0;

// (caches that outlive any one avatar: made on first use and cleared in HumanAvatar::clear_caches, called when the module shuts down)
Dictionary *g_face_meshes = nullptr; // face key -> {eyes, centres, body, Brows, Lashes}: the meshes avatars with the same face share
Dictionary *g_body_meshes = nullptr; // gender -> the finished body ArrayMesh, shared by every avatar of it
Dictionary &face_meshes() {
	if (g_face_meshes == nullptr) {
		g_face_meshes = new Dictionary();
	}
	return *g_face_meshes;
}
Dictionary &body_meshes() {
	if (g_body_meshes == nullptr) {
		g_body_meshes = new Dictionary();
	}
	return *g_body_meshes;
}

String lower_gender(const String &p_gender) {
	return p_gender.to_lower();
}

Node *instantiate_scene(const String &p_path) {
	Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(p_path);
	if (scene.is_null()) {
		return nullptr;
	}
	return scene->instantiate();
}

template <typename T>
T *first_of(Node *p_root, const char *p_type) {
	const TypedArray<Node> found = p_root->find_children("*", p_type, true, false);
	if (found.is_empty()) {
		return nullptr;
	}
	return Object::cast_to<T>((Object *)found[0]);
}

// The mesh instance of a glb, taken out of its scene (an accessory's glb carries a copy of the skeleton we do not want).
MeshInstance3D *take_mesh(const String &p_path) {
	Node *scene = instantiate_scene(p_path);
	if (scene == nullptr) {
		return nullptr;
	}
	MeshInstance3D *found = first_of<MeshInstance3D>(scene, "MeshInstance3D");
	if (found != nullptr) {
		found->get_parent()->remove_child(found);
	}
	memdelete(scene);
	return found;
}

Vector3 centre_of(const PackedVector3Array &p_points) {
	Vector3 low(INFINITY, INFINITY, INFINITY);
	Vector3 high(-INFINITY, -INFINITY, -INFINITY);
	for (int i = 0; i < p_points.size(); i++) {
		low = low.min(p_points[i]);
		high = high.max(p_points[i]);
	}
	return (low + high) * 0.5f;
}

struct VKey {
	int x, y, z;
	bool operator==(const VKey &o) const { return x == o.x && y == o.y && z == o.z; }
};
struct VHash {
	size_t operator()(const VKey &k) const { return (size_t)(k.x * 73856093) ^ (size_t)(k.y * 19349663) ^ (size_t)(k.z * 83492791); }
};
VKey key_of(const Vector3 &p_point) { // (Vector3i(Vector3): truncates toward zero)
	return VKey{ (int)p_point.x, (int)p_point.y, (int)p_point.z };
}

// the vertex in the cell next to `key` (the rounding to 0.1 mm can land a vertex in a neighbouring cell), or -1
int nearest(const std::unordered_map<VKey, int, VHash> &p_lookup, const VKey &p_key) {
	for (int dx = -1; dx <= 1; dx++) {
		for (int dy = -1; dy <= 1; dy++) {
			for (int dz = -1; dz <= 1; dz++) {
				const auto it = p_lookup.find(VKey{ p_key.x + dx, p_key.y + dy, p_key.z + dz });
				if (it != p_lookup.end()) {
					return it->second;
				}
			}
		}
	}
	return -1;
}

Ref<ArrayMesh> smooth_hip_skin(const Ref<ArrayMesh> &p_mesh, Skeleton3D *p_skeleton) {
	PackedInt32Array bones;
	for (const char *bone_name : HIP_SMOOTH_BONES) {
		const int bone = p_skeleton->find_bone(bone_name);
		if (bone >= 0) {
			bones.push_back(bone);
		}
	}
	Ref<ArrayMesh> smoothed = HumanRig::smooth_skin(p_mesh, bones, HIP_SMOOTH_PASSES, HIP_SMOOTH_AMOUNT);
	return smoothed.is_valid() ? smoothed : p_mesh;
}

// The rigged body's mesh (its skin: bones and weights, the six body shapes) with the body glb's other blend shapes (the face shapes). The two glbs have the same
// vertices but NOT in the same order (and not in the same space), so each shape is carried over by matching a vertex to the body glb's vertex at the same place
// in the base shape (to 0.1 mm); the shape's move there is added to the rigged vertex.
Ref<ArrayMesh> with_face_shapes(const Ref<ArrayMesh> &p_rigged, const String &p_body_path) {
	Node *scene = instantiate_scene(p_body_path);
	if (scene == nullptr) {
		return p_rigged;
	}
	MeshInstance3D *full_instance = first_of<MeshInstance3D>(scene, "MeshInstance3D");
	Ref<ArrayMesh> full = full_instance->get_mesh();
	Array arrays = p_rigged->surface_get_arrays(0);
	const PackedVector3Array positions = arrays[Mesh::ARRAY_VERTEX];
	const PackedVector3Array full_positions = Array(full->surface_get_arrays(0))[Mesh::ARRAY_VERTEX];
	// the rigged mesh's vertices and the body glb's may sit in different frames (the skeleton's armature): find the offset that lines them up (their centres)
	const Vector3 offset = centre_of(positions) - centre_of(full_positions);
	std::unordered_map<VKey, int, VHash> lookup;
	for (int i = 0; i < full_positions.size(); i++) {
		lookup.emplace(key_of((full_positions[i] + offset) * 10000.0f), i);
	}
	std::vector<int> map(positions.size());
	int missed = 0;
	for (int i = 0; i < positions.size(); i++) {
		const VKey key = key_of(positions[i] * 10000.0f);
		const auto it = lookup.find(key);
		int found = it != lookup.end() ? it->second : -1;
		if (found < 0) {
			found = nearest(lookup, key);
		}
		if (found < 0) {
			missed++;
			found = 0;
		}
		map[i] = found;
	}
	if (missed > positions.size() / 50) {
		UtilityFunctions::push_error(vformat("HumanAvatar: only %d of %d body vertices matched the body glb; the face shapes are left out", (int)positions.size() - missed, (int)positions.size()));
		memdelete(scene);
		return p_rigged;
	}
	const Array full_blend = full->surface_get_blend_shape_arrays(0);
	const PackedVector3Array &full_base = full_positions;
	const Array rigged_blend = p_rigged->surface_get_blend_shape_arrays(0);
	Ref<ArrayMesh> result;
	result.instantiate();
	Array blend_arrays;
	std::map<String, bool> have;
	for (int i = 0; i < p_rigged->get_blend_shape_count(); i++) {
		result->add_blend_shape(p_rigged->get_blend_shape_name(i));
		have[String(p_rigged->get_blend_shape_name(i))] = true;
		blend_arrays.push_back(rigged_blend[i]);
	}
	for (int i = 0; i < full->get_blend_shape_count(); i++) {
		const StringName shape_name = full->get_blend_shape_name(i);
		if (have.count(String(shape_name)) > 0) {
			continue;
		}
		const PackedVector3Array shape_positions = Array(full_blend[i])[Mesh::ARRAY_VERTEX];
		PackedVector3Array moved;
		moved.resize(positions.size());
		for (int k = 0; k < positions.size(); k++) {
			const int m = map[k];
			moved[k] = positions[k] + (shape_positions[m] - full_base[m]);
		}
		Array shape;
		shape.resize(Mesh::ARRAY_MAX);
		shape[Mesh::ARRAY_VERTEX] = moved;
		shape[Mesh::ARRAY_NORMAL] = arrays[Mesh::ARRAY_NORMAL];
		blend_arrays.push_back(shape);
		result->add_blend_shape(shape_name);
	}
	result->set_blend_shape_mode(p_rigged->get_blend_shape_mode());
	const int weights_per_vertex = positions.size() > 0 ? (int)PackedFloat32Array(arrays[Mesh::ARRAY_WEIGHTS]).size() / (int)positions.size() : 0;
	result->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays, blend_arrays, Dictionary(), weights_per_vertex == 8 ? Mesh::ARRAY_FLAG_USE_8_BONE_WEIGHTS : 0);
	memdelete(scene);
	return result;
}

// The mesh as it is drawn now: its blend shapes added into the base vertices, no shapes left (the cloth solver reads only the base vertices).
Ref<ArrayMesh> baked_shapes(MeshInstance3D *p_target) {
	Ref<ArrayMesh> source = p_target->get_mesh();
	Ref<ArrayMesh> baked;
	baked.instantiate();
	const bool relative = source->get_blend_shape_mode() == Mesh::BLEND_SHAPE_MODE_RELATIVE;
	for (int surface = 0; surface < source->get_surface_count(); surface++) {
		Array arrays = source->surface_get_arrays(surface);
		const Array shapes = source->surface_get_blend_shape_arrays(surface);
		const PackedVector3Array base = arrays[Mesh::ARRAY_VERTEX];
		PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
		vertices = vertices.duplicate();
		for (int shape = 0; shape < source->get_blend_shape_count(); shape++) {
			const double amount = p_target->get_blend_shape_value(shape);
			if (std::fabs(amount) < 0.00001) {
				continue;
			}
			const PackedVector3Array moved = Array(shapes[shape])[Mesh::ARRAY_VERTEX];
			for (int v = 0; v < vertices.size(); v++) {
				vertices[v] += (relative ? moved[v] : moved[v] - base[v]) * (real_t)amount;
			}
		}
		arrays[Mesh::ARRAY_VERTEX] = vertices;
		const uint64_t flags = (uint64_t)source->surface_get_format(surface) & (uint64_t)Mesh::ARRAY_FLAG_USE_8_BONE_WEIGHTS;
		baked->add_surface_from_arrays(source->surface_get_primitive_type(surface), arrays, Array(), Dictionary(), flags);
		baked->surface_set_material(surface, source->surface_get_material(surface));
	}
	return baked;
}

// The garment's free weight (vertex colour blue) scaled down above the hem band: the hem swings, the sleeves and the chest stay near the skin.
Ref<ArrayMesh> loosen_hem(const Ref<ArrayMesh> &p_mesh) {
	Array arrays = p_mesh->surface_get_arrays(0);
	const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
	PackedColorArray colors = arrays[Mesh::ARRAY_COLOR];
	if (colors.size() != vertices.size() || vertices.size() == 0) {
		return p_mesh;
	}
	double lowest = INFINITY;
	for (int i = 0; i < vertices.size(); i++) {
		lowest = std::fmin(lowest, (double)vertices[i].y);
	}
	for (int i = 0; i < vertices.size(); i++) {
		if ((double)vertices[i].y > lowest + HEM_BAND) {
			Color c = colors[i];
			c.b *= (float)BODY_TRAVEL_SHARE;
			colors[i] = c;
		}
	}
	arrays[Mesh::ARRAY_COLOR] = colors;
	Ref<ArrayMesh> result;
	result.instantiate();
	result->add_surface_from_arrays(p_mesh->surface_get_primitive_type(0), arrays, Array(), Dictionary(), (uint64_t)p_mesh->surface_get_format(0) & (uint64_t)Mesh::ARRAY_FLAG_USE_8_BONE_WEIGHTS);
	result->surface_set_material(0, p_mesh->surface_get_material(0));
	return result;
}

// The garments the recipes mark as cloth are given to GPUClothSolvers, as the body lab does it: the solver reads the base vertices of the meshes, so the body
// (a hidden copy, the collider) and those garments are BAKED to the shapes they show now; the skeleton moves them, the solver lets the cloth hang and swing.
// The solvers are children of the avatar's root and start when it enters the tree. The shoes stay skinned.
void simulate_cloth(Node3D *p_root, Skeleton3D *p_skeleton, MeshInstance3D *p_body, const Dictionary &p_outfit) {
	const Array garments = p_outfit["garments"];
	const Array pieces = p_outfit["pieces"];
	std::vector<int> simulated;
	for (int i = 0; i < garments.size(); i++) {
		if (ClothSetup::is_simulated(garments[i])) {
			simulated.push_back(i);
		}
	}
	if (simulated.empty()) {
		return;
	}
	Ref<Script> solver_script = ResourceLoader::get_singleton()->load("res://addons/godot_gpu_cloth/src/gpu_cloth_solver.gd");
	if (solver_script.is_null()) {
		return;
	}
	MeshInstance3D *collider = memnew(MeshInstance3D);
	collider->set_name("ClothCollider");
	collider->set_mesh(baked_shapes(p_body));
	collider->set_skin(p_body->get_skin());
	collider->set_visible(false);
	p_skeleton->add_child(collider);
	collider->set_skeleton_path(NodePath(".."));
	Array solvers;
	for (const int i : simulated) {
		const Dictionary garment = garments[i];
		MeshInstance3D *piece = Object::cast_to<MeshInstance3D>((Object *)pieces[i]);
		piece->set_mesh(baked_shapes(piece));
		Object *solver = solver_script->call("new");
		Object::cast_to<Node>(solver)->set_name(String(garment["name"]) + String("Cloth"));
		ClothSetup::configure(solver, garment);
		solver->set("cloth_material", piece->get_material_override());
		const Array covers = garment.get("covers", Array());
		if (!covers.has("forearm")) {
			solver->set("weld_epsilon", 0.01); // (the trousers: their middle seam has vertices a few mm apart and drew a dark line down the back; 1 cm closes it; on the shirt it opened holes in the sleeves)
		}
		if (covers.has("forearm")) {
			// the shirt: free 4-8 cm from the skinned shape the sleeve lagged and the swinging arm showed through it, but 2 cm made the hem stiff: the travel is 5 cm and
			// only the hem's band keeps the whole of it (the rest of the shirt has half of it and follows the skin a little)
			solver->set("max_travel_distance", SHIRT_TRAVEL);
			piece->set_mesh(loosen_hem(piece->get_mesh()));
		}
		solver->set("use_final_pose", true); // (the pose after the foot IK: read from outside the modifiers the cloth followed the leg's pose before the IK moved it)
		piece->set_material_override(Ref<Material>()); // (the solver puts its own copy on the surface; an instance override would win over it and show the skinned mesh)
		solver->set("target_mesh", NodePath(String("../") + String(p_root->get_path_to(piece))));
		solver->set("skeleton", NodePath(String("../") + String(p_root->get_path_to(p_skeleton))));
		solver->set("body_mesh", NodePath(String("../") + String(p_root->get_path_to(collider))));
		solvers.push_back(solver);
	}
	ClothSetup::connect_peers(solvers);
	for (int i = 0; i < solvers.size(); i++) {
		p_root->add_child(Object::cast_to<Node>((Object *)solvers[i]));
	}
	p_root->set_meta("human_cloth_solvers", solvers);
}

// --- the skin ---

// The flat skin colour from the tone (along the Monk scale) and the undertone: the editor's own mapping (human_body_lab.gd _apply_skin_tone).
Color skin_colour(const Dictionary &p_values) {
	const double tone = CLAMP((double)p_values.get(StringName("skin_tone"), 0.45), 0.0, 1.0) * (double)(SKIN_TONE_COUNT - 1);
	const int i = std::min((int)tone, SKIN_TONE_COUNT - 2);
	Color c = skin_tone_at(i).lerp(skin_tone_at(i + 1), (float)(tone - (double)i));
	const double f = tone / (double)(SKIN_TONE_COUNT - 1);
	c = Color((float)(c.r * (1.03 + 0.14 * f)), (float)(c.g * (0.90 - 0.02 * f)), (float)(c.b * (0.84 - 0.10 * f))) * (float)Math::lerp(0.88, 1.0, f);
	const double under = CLAMP((double)p_values.get(StringName("undertone"), 0.0), -1.0, 1.0);
	if (under < 0.0) {
		c = Color((float)(c.r * (1.0 - 0.03 * under)), (float)(c.g * (1.0 + 0.05 * under)), (float)(c.b * (1.0 - 0.02 * under)));
	} else {
		c = Color((float)(c.r * (1.0 - 0.03 * under)), (float)(c.g * (1.0 + 0.03 * under)), (float)(c.b * (1.0 - 0.08 * under)));
	}
	return c;
}

Ref<ShaderMaterial> skin_material(const Dictionary &p_state) {
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(ResourceLoader::get_singleton()->load("res://shaders/human_skin.gdshader"));
	Dictionary values;
	if (Variant(p_state.get("skin_values", Variant())).get_type() == Variant::DICTIONARY) {
		values = p_state["skin_values"];
	}
	const Array keys = values.keys();
	for (int i = 0; i < keys.size(); i++) {
		material->set_shader_parameter(StringName(String(keys[i])), values[keys[i]]);
	}
	material->set_shader_parameter("skin_color", skin_colour(values));
	const String skin_file = String(p_state.get("skin_file", ""));
	if (!skin_file.is_empty()) {
		Ref<Texture2D> texture = ResourceLoader::get_singleton()->load(vformat("res://assets/models/humans/skins/%s.jpg", skin_file));
		if (texture.is_valid()) {
			material->set_shader_parameter("skin_tex", texture);
			material->set_shader_parameter("has_skin_tex", true);
			const String normal_path = vformat("res://assets/models/humans/skins/%s_n.png", skin_file);
			const String spec_path = vformat("res://assets/models/humans/skins/%s_s.jpg", skin_file);
			if (ResourceLoader::get_singleton()->exists(normal_path)) {
				material->set_shader_parameter("skin_normal", ResourceLoader::get_singleton()->load(normal_path));
				material->set_shader_parameter("has_skin_normal", true);
			}
			if (ResourceLoader::get_singleton()->exists(spec_path)) {
				material->set_shader_parameter("skin_spec", ResourceLoader::get_singleton()->load(spec_path));
				material->set_shader_parameter("has_skin_spec", true);
			}
		}
	}
	return material;
}

// The skin's face zones (nose tip, top of the head, chin, mouth line): worked out from the body mesh. The editor's own computation (human_body_lab.gd
// _compute_face_frame). The zones that need the joints (knees, elbows, knuckles, nails) are left off here: the skin shader reads the skinned position, so a
// rest-pose joint zone would slide off the joint as soon as the character walks.
void apply_face_frame(const Ref<ShaderMaterial> &p_material, const Ref<Mesh> &p_mesh) {
	if (p_mesh.is_null() || p_mesh->get_surface_count() == 0) {
		return;
	}
	const PackedVector3Array vertices = Array(p_mesh->surface_get_arrays(0))[Mesh::ARRAY_VERTEX];
	double top = -INFINITY;
	for (int i = 0; i < vertices.size(); i++) {
		top = std::fmax(top, (double)vertices[i].y);
	}
	Vector3 nose(0.0f, 0.0f, -INFINITY);
	for (int i = 0; i < vertices.size(); i++) {
		const Vector3 p = vertices[i];
		if ((double)p.y > top - 0.25 && std::fabs((double)p.x) < 0.006 && p.z > nose.z) {
			nose = p;
		}
	}
	if (std::isinf((double)nose.z)) {
		p_material->set_shader_parameter("has_face", false);
		return;
	}
	double chin_y = nose.y;
	for (int i = 0; i < vertices.size(); i++) {
		const Vector3 p = vertices[i];
		if (std::fabs((double)p.x) < 0.006 && (double)p.y > top - 0.27 && (double)p.z > (double)nose.z - 0.045) {
			chin_y = std::fmin(chin_y, (double)p.y);
		}
	}
	p_material->set_shader_parameter("face_nose", nose);
	std::map<int, double> front_z;
	for (int i = 0; i < vertices.size(); i++) {
		const Vector3 p = vertices[i];
		if (std::fabs((double)p.x) < 0.004 && (double)p.y < (double)nose.y - 0.015 && (double)p.y > (double)nose.y - 0.05) {
			const int step = (int)std::round(((double)nose.y - (double)p.y) * 1000.0);
			const auto it = front_z.find(step);
			front_z[step] = it == front_z.end() ? (double)p.z : std::fmax(it->second, (double)p.z);
		}
	}
	int upper_step = -1;
	for (int step = 18; step < 36; step++) {
		if (front_z.count(step) > 0 && (upper_step < 0 || front_z[step] > front_z[upper_step])) {
			upper_step = step;
		}
	}
	int mouth_step = -1;
	if (upper_step >= 0) {
		double best = INFINITY;
		for (int step = upper_step + 1; step < 50; step++) {
			if (front_z.count(step) == 0) {
				continue;
			}
			const double z = front_z[step];
			const double before = front_z.count(step - 1) > 0 ? front_z[step - 1] : z;
			const double after = front_z.count(step + 1) > 0 ? front_z[step + 1] : z;
			const double around = std::fmax(before, after);
			if (z < around - 0.004) {
				continue;
			}
			if (z < best) {
				best = z;
				mouth_step = step;
			} else if (z > best + 0.0005) {
				break;
			}
		}
	}
	p_material->set_shader_parameter("has_mouth", mouth_step >= 0);
	if (mouth_step >= 0) {
		p_material->set_shader_parameter("mouth_y", (double)nose.y - (double)mouth_step * 0.001);
	}
	p_material->set_shader_parameter("face_top", top);
	p_material->set_shader_parameter("face_chin", chin_y);
	p_material->set_shader_parameter("has_face", true);
}

void set_eye_centre(const Ref<ShaderMaterial> &p_material, const PackedVector3Array &p_eyes) {
	if (p_eyes.size() >= 2) {
		p_material->set_shader_parameter("face_eye", p_eyes[0]);
		p_material->set_shader_parameter("has_eye", true);
	}
}

// --- the eyes, brows and lashes ---

Ref<ShaderMaterial> eye_material(const Dictionary &p_state) {
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(ResourceLoader::get_singleton()->load("res://shaders/human_eye.gdshader"));
	const Color iris = Variant(p_state.get("eye_color", Variant())).get_type() == Variant::COLOR ? Color(p_state["eye_color"]) : Color(0.32f, 0.2f, 0.1f);
	const Color other = Variant(p_state.get("eye_color_other", Variant())).get_type() == Variant::COLOR ? Color(p_state["eye_color_other"]) : iris;
	material->set_shader_parameter("iris_color", iris);
	material->set_shader_parameter("iris_color_other", other);
	material->set_shader_parameter("different_eyes", (bool)p_state.get("different_eyes", false));
	material->set_shader_parameter("iris_radius_deg", (double)p_state.get("iris_deg", 26.0));
	material->set_shader_parameter("pupil_size", (double)p_state.get("pupil", 0.38));
	material->set_shader_parameter("sclera_tint", (double)p_state.get("sclera_tint", 0.0));
	material->set_shader_parameter("vein_amount", (double)p_state.get("veins", 0.25));
	return material;
}

PackedVector3Array eye_centres(const Ref<ArrayMesh> &p_eyes) {
	Vector3 plus;
	Vector3 minus;
	int n_plus = 0;
	int n_minus = 0;
	const PackedVector3Array points = Array(p_eyes->surface_get_arrays(0))[Mesh::ARRAY_VERTEX];
	for (int i = 0; i < points.size(); i++) {
		const Vector3 p = points[i];
		if (p.x > 0.0f) {
			plus += p;
			n_plus++;
		} else {
			minus += p;
			n_minus++;
		}
	}
	PackedVector3Array result;
	if (n_plus == 0 || n_minus == 0) {
		return result;
	}
	result.push_back(plus / (real_t)n_plus);
	result.push_back(minus / (real_t)n_minus);
	return result;
}

// the mesh with the face shapes applied (HumanHair.bake_shapes), or the mesh itself when there are none
Ref<ArrayMesh> baked(const Ref<ArrayMesh> &p_mesh, const Dictionary &p_face_values) {
	PackedStringArray names;
	PackedFloat32Array values;
	const Array keys = p_face_values.keys();
	for (int i = 0; i < keys.size(); i++) {
		const double value = p_face_values[keys[i]];
		if (std::fabs(value) > 0.0001) {
			names.push_back(String(keys[i]));
			values.push_back((float)value);
		}
	}
	if (names.is_empty()) {
		return p_mesh;
	}
	return HumanHair::bake_shapes(p_mesh, names, values);
}

String brow_style_for(const String &p_saved) {
	if (p_saved == "_mf") {
		return "thick_flat";
	}
	if (p_saved == "_mf03") {
		return "thin_straight";
	}
	if (p_saved == "_mf06") {
		return "thick_arched";
	}
	if (p_saved == "_mf09") {
		return "medium_arched";
	}
	return "thick_arched";
}

// The lid-rim rows (assets/models/humans/<gender>_lash_rows.json) tied to the NEUTRAL body's vertices, and their mirror for the other eye.
Dictionary lash_rows(const String &p_gender) {
	Ref<FileAccess> file = FileAccess::open(vformat("res://assets/models/humans/%s_lash_rows.json", lower_gender(p_gender)), FileAccess::READ);
	if (file.is_null()) {
		return Dictionary();
	}
	const Dictionary data = JSON::parse_string(file->get_as_text());
	Node *scene = instantiate_scene(p_gender == "Female" ? FEMALE_GLB : MALE_GLB);
	Ref<ArrayMesh> neutral_mesh = first_of<MeshInstance3D>(scene, "MeshInstance3D")->get_mesh();
	Ref<HumanHairBody> neutral = HumanHair::prepare(neutral_mesh);
	memdelete(scene);
	Array plus;
	Array minus;
	const Array rows = data["rows"];
	for (int r = 0; r < rows.size(); r++) {
		const Array row = rows[r];
		PackedVector3Array points;
		PackedVector3Array mirrored;
		for (int i = 0; i < row.size(); i++) {
			const Array p = row[i];
			points.push_back(Vector3((real_t)(double)p[0], (real_t)(double)p[1], (real_t)(double)p[2]));
			mirrored.push_back(Vector3((real_t)-(double)p[0], (real_t)(double)p[1], (real_t)(double)p[2]));
		}
		plus.push_back(HumanBrows::bind_points(neutral, points));
		minus.push_back(HumanBrows::bind_points(neutral, mirrored));
	}
	Dictionary out;
	out["plus"] = plus;
	out["minus"] = minus;
	return out;
}

Array face_hair(const Dictionary &p_state, const String &p_gender, const Ref<ArrayMesh> &p_face_body, const PackedVector3Array &p_eyes, Dictionary &p_face) {
	Array pieces;
	if (p_eyes.size() < 2) {
		return pieces;
	}
	Ref<Shader> hair_shader = ResourceLoader::get_singleton()->load("res://shaders/human_face_hair.gdshader");
	const Color colour = Variant(p_state.get("brow_color", Variant())).get_type() == Variant::COLOR ? Color(p_state["brow_color"]) : Color(0.1f, 0.07f, 0.05f);
	const double grey = p_state.get("brow_grey", 0.0);
	Ref<HumanHairBody> body_data; // (made when a mesh is not shared yet)
	const double thickness = p_state.get("brow_thickness", 1.0);
	Dictionary brow_params = HumanBrows::default_params_for(p_gender);
	brow_params["eyes"] = p_eyes;
	brow_params["style"] = brow_style_for(String(p_state.get("brow_style", "_mf")));
	brow_params["height"] = (double)p_state.get("brow_height", 3.0);
	brow_params["thickness"] = thickness;
	if (!p_face.has("Brows")) {
		if (body_data.is_null()) {
			body_data = HumanHair::prepare(p_face_body);
		}
		const Dictionary brows = HumanBrows::build_arrays(body_data, brow_params);
		p_face["Brows"] = brows.has("arrays") ? Variant(HumanHair::make_mesh(brows)) : Variant();
	}
	if (Variant(p_face["Brows"]).get_type() == Variant::OBJECT && (Object *)p_face["Brows"] != nullptr) {
		Ref<ShaderMaterial> material;
		material.instantiate();
		material->set_shader(hair_shader);
		material->set_shader_parameter("hair_color", colour);
		material->set_shader_parameter("grey", grey);
		material->set_shader_parameter("brow_density", (double)p_state.get("brow_density", 0.8));
		MeshInstance3D *piece = memnew(MeshInstance3D);
		piece->set_name("Brows");
		piece->set_mesh(p_face["Brows"]);
		piece->set_material_override(material);
		pieces.push_back(piece);
	}
	if (!p_face.has("Lashes")) {
		p_face["Lashes"] = Variant();
		const Dictionary rows = lash_rows(p_gender);
		if (!rows.is_empty()) {
			if (body_data.is_null()) {
				body_data = HumanHair::prepare(p_face_body);
			}
			Dictionary lash_params;
			lash_params["eyes"] = p_eyes;
			lash_params["rows_plus"] = rows["plus"];
			lash_params["rows_minus"] = rows["minus"];
			lash_params["length"] = (double)p_state.get("lash_length", 1.0);
			lash_params["curl"] = (double)p_state.get("lash_curl", 0.6);
			lash_params["thickness"] = thickness;
			lash_params["seed"] = 1;
			const Dictionary lashes = HumanBrows::build_lashes(body_data, lash_params);
			if (lashes.has("arrays")) {
				p_face["Lashes"] = HumanHair::make_mesh(lashes);
			}
		}
	}
	if (Variant(p_face["Lashes"]).get_type() == Variant::OBJECT && (Object *)p_face["Lashes"] != nullptr) {
		Ref<ShaderMaterial> lash_material;
		lash_material.instantiate();
		lash_material->set_shader(hair_shader);
		lash_material->set_shader_parameter("is_lash", true);
		lash_material->set_shader_parameter("hair_color", colour);
		lash_material->set_shader_parameter("grey", grey);
		MeshInstance3D *lash_piece = memnew(MeshInstance3D);
		lash_piece->set_name("Lashes");
		lash_piece->set_mesh(p_face["Lashes"]);
		lash_piece->set_material_override(lash_material);
		pieces.push_back(lash_piece);
	}
	return pieces;
}

// The skin shader darkens the scalp (where the hair grows) to the colour of the hair roots: the weights come with the hair mesh (the editor's _upload_scalp).
void upload_scalp(const Ref<ShaderMaterial> &p_skin, const Ref<ArrayMesh> &p_built, const Color &p_colour) {
	if (!p_built->has_meta("hair_scalp_weight")) {
		return;
	}
	const PackedFloat32Array weights = p_built->get_meta("hair_scalp_weight");
	const int width = 1024;
	const int height = (int)std::ceil((double)weights.size() / (double)width);
	PackedFloat32Array padded;
	padded.resize(width * height);
	padded.fill(0.0f);
	for (int i = 0; i < weights.size(); i++) {
		padded[i] = weights[i];
	}
	Ref<Image> image = Image::create_from_data(width, height, false, Image::FORMAT_RF, padded.to_byte_array());
	p_skin->set_shader_parameter("scalp_tex", ImageTexture::create_from_image(image));
	p_skin->set_shader_parameter("scalp_width", width);
	if (p_built->has_meta("hair_mouth")) {
		const Vector3 mouth = p_built->get_meta("hair_mouth");
		p_skin->set_shader_parameter("lip_info", mouth);
		p_skin->set_shader_parameter("has_lips", mouth != Vector3());
	}
	p_skin->set_shader_parameter("has_scalp", true);
	p_skin->set_shader_parameter("scalp_color", p_colour * 0.55f);
}

// The saved outfit's garments skinned with the body's weights (as the underwear), the way the rig lab wears them: {"name", "pieces", "lift"}.
// An unknown or unbuilt outfit leaves the underwear.
Dictionary outfit(const Dictionary &p_state, const String &p_gender, MeshInstance3D *p_body, Skeleton3D *p_skeleton, MeshInstance3D *p_underwear) {
	Dictionary result;
	result["name"] = "underwear";
	result["pieces"] = Array();
	result["lift"] = 0.0;
	result["garments"] = Array();
	const String wanted = String(p_state.get("clothes", "")).to_lower().replace(" ", "_");
	if (wanted.is_empty() || wanted == "underwear" || !ClothSetup::outfit_names().has(wanted)) {
		return result;
	}
	const Dictionary the_outfit = ClothSetup::load_outfit(wanted);
	const String base = vformat("res://assets/models/humans/%s_", lower_gender(p_gender));
	const Array garments = the_outfit.get("garments", Array());
	for (int i = 0; i < garments.size(); i++) {
		const Dictionary garment = garments[i];
		const String path = base + vformat("%s_%s.glb", String(the_outfit["name"]), String(garment["name"]));
		if (!ResourceLoader::get_singleton()->exists(path)) {
			UtilityFunctions::push_warning(vformat("HumanAvatar: %s%s_%s.glb is not built (tools/blender/build_outfit.py): the underwear instead", base, String(the_outfit["name"]), String(garment["name"])));
			return result;
		}
	}
	if (garments.is_empty()) {
		return result;
	}
	Dictionary flaws;
	if (Variant(p_state.get("cloth_flaws", Variant())).get_type() == Variant::DICTIONARY) {
		flaws = p_state["cloth_flaws"];
	}
	const Variant materials_variant = ClothSetup::materials();
	const Dictionary materials = materials_variant.get_type() == Variant::DICTIONARY ? Dictionary(materials_variant) : Dictionary();
	Array pieces;
	Array cloth_materials;
	for (int i = 0; i < garments.size(); i++) {
		const Dictionary garment = garments[i];
		Ref<ShaderMaterial> cloth;
		cloth.instantiate();
		cloth->set_shader(ResourceLoader::get_singleton()->load(ClothSetup::shader_path(garment)));
		const Dictionary material_entry = Dictionary(materials.get(String(garment.get("material", "linen")), Dictionary()));
		const Dictionary look = Dictionary(material_entry.get("look", Dictionary()));
		const Array look_keys = look.keys();
		for (int k = 0; k < look_keys.size(); k++) {
			cloth->set_shader_parameter(StringName(String(look_keys[k])), (double)look[look_keys[k]]);
		}
		Array colour = Array();
		colour.push_back(0.6);
		colour.push_back(0.55);
		colour.push_back(0.45);
		const Dictionary colours = Dictionary(the_outfit.get("colours", Dictionary()));
		const Dictionary per_garment = Dictionary(colours.get(garment["name"], Dictionary()));
		if (per_garment.has(lower_gender(p_gender))) {
			colour = per_garment[lower_gender(p_gender)];
		}
		cloth->set_shader_parameter("cloth_color", Color((float)(double)colour[0], (float)(double)colour[1], (float)(double)colour[2]));
		cloth->set_shader_parameter("imperfection", (double)flaws.get("imperfection", 0.3));
		MeshInstance3D *piece = take_mesh(base + vformat("%s_%s.glb", String(the_outfit["name"]), String(garment["name"])));
		piece->set_material_override(cloth);
		HumanRig::attach_skinned(piece, p_body, p_skeleton);
		pieces.push_back(piece);
		cloth_materials.push_back(cloth);
	}
	p_underwear->set_visible(false);
	ClothSetup::apply_covered(garments, pieces, cloth_materials);
	result["name"] = the_outfit["name"];
	result["pieces"] = pieces;
	result["lift"] = ClothSetup::footwear_lift(garments);
	result["garments"] = garments;
	return result;
}
} // namespace

// ---------------------------------------------------------------------------------------------------------
// HumanAvatar

void HumanAvatar::_bind_methods() {
	ClassDB::bind_static_method("HumanAvatar", D_METHOD("set_build_without_head_hair", "value"), &HumanAvatar::set_build_without_head_hair);
	ClassDB::bind_static_method("HumanAvatar", D_METHOD("get_build_without_head_hair"), &HumanAvatar::get_build_without_head_hair);
	ClassDB::bind_static_method("HumanAvatar", D_METHOD("set_saved_hair_lod", "value"), &HumanAvatar::set_saved_hair_lod);
	ClassDB::bind_static_method("HumanAvatar", D_METHOD("get_saved_hair_lod"), &HumanAvatar::get_saved_hair_lod);
	ClassDB::bind_static_method("HumanAvatar", D_METHOD("clear_caches"), &HumanAvatar::clear_caches);
	ClassDB::bind_static_method("HumanAvatar", D_METHOD("build_saved", "character_name", "dir", "simulate_cloth", "hair_async"), &HumanAvatar::build_saved, DEFVAL("user://characters"), DEFVAL(false), DEFVAL(false));
	ClassDB::bind_static_method("HumanAvatar", D_METHOD("build", "state", "hair_lod", "simulate_cloth", "hair_async"), &HumanAvatar::build, DEFVAL(1), DEFVAL(false), DEFVAL(false));
	ClassDB::bind_static_method("HumanAvatar", D_METHOD("rig_of", "avatar"), &HumanAvatar::rig_of);
}

void HumanAvatar::set_build_without_head_hair(bool p_value) { g_build_without_head_hair = p_value; }
bool HumanAvatar::get_build_without_head_hair() { return g_build_without_head_hair; }
void HumanAvatar::set_saved_hair_lod(int p_value) { g_saved_hair_lod = p_value; }
int HumanAvatar::get_saved_hair_lod() { return g_saved_hair_lod; }

void HumanAvatar::clear_caches() {
	if (g_face_meshes != nullptr) {
		delete g_face_meshes;
		g_face_meshes = nullptr;
	}
	if (g_body_meshes != nullptr) {
		delete g_body_meshes;
		g_body_meshes = nullptr;
	}
}

// "--avatar-profile" prints how long each stage of a build takes
void HumanAvatar::_lap(const String &p_label) {
	if (!OS::get_singleton()->get_cmdline_user_args().has("--avatar-profile")) {
		return;
	}
	const int64_t now = (int64_t)Time::get_singleton()->get_ticks_usec();
	if (p_label == "begin") {
		g_lap_start = now;
	} else {
		UtilityFunctions::print(vformat("HUMAN_AVATAR_BUILD %-22s %6.0f ms (at %6.0f ms)", p_label, (double)(now - g_lap_last) / 1000.0, (double)(now - g_lap_start) / 1000.0));
	}
	g_lap_last = now;
}

Ref<HumanRig> HumanAvatar::rig_of(Node *p_avatar) {
	if (p_avatar == nullptr) {
		return Ref<HumanRig>();
	}
	return Ref<HumanRig>(Object::cast_to<HumanRig>((Object *)p_avatar->get_meta(META_RIG, Variant())));
}

// The saved character `character_name` (CharacterStore, `dir`) as a game character, or null when there is no such character.
Node3D *HumanAvatar::build_saved(const String &p_character_name, const String &p_dir, bool p_simulate_cloth, bool p_hair_async) {
	const Dictionary state = CharacterStore::load_character(p_dir, p_character_name);
	if (state.is_empty()) {
		return nullptr;
	}
	return build(state, g_saved_hair_lod, p_simulate_cloth, p_hair_async);
}

// `simulate_cloth`: the garments the recipes mark as cloth (shirt, trousers) hang and swing on the GPU cloth solver instead of following the skeleton (needs a renderer
// with a RenderingDevice: ignored headless).
Node3D *HumanAvatar::build(const Dictionary &p_state, int p_hair_lod, bool p_simulate_cloth, bool p_hair_async) {
	_lap("begin");
	String gender = String(p_state.get("gender", "Male"));
	if (gender != "Male" && gender != "Female") {
		gender = "Male";
	}
	const String glb = gender == "Female" ? FEMALE_GLB : MALE_GLB;
	const String rig_json = gender == "Female" ? FEMALE_RIG : MALE_RIG;
	Node3D *root = Object::cast_to<Node3D>(instantiate_scene(glb));
	if (root == nullptr) {
		return nullptr;
	}
	root->set_name("HumanAvatar");
	Skeleton3D *skeleton = first_of<Skeleton3D>(root, "Skeleton3D");
	MeshInstance3D *body = first_of<MeshInstance3D>(root, "MeshInstance3D");
	Dictionary face_values;
	if (Variant(p_state.get("face_values", Variant())).get_type() == Variant::DICTIONARY) {
		face_values = p_state["face_values"];
	}
	const String base = vformat("res://assets/models/humans/%s_", lower_gender(gender));
	// the rigged glb has only the six body shapes: the face shapes come from the body glb (the same vertices) onto the rigged skin.
	// The finished body mesh is the same for every avatar of a gender, so it is built once and SHARED (the skeleton, skin and blend shape values stay per avatar).
	Ref<ArrayMesh> shared_body = body_meshes().get(gender, Variant());
	if (shared_body.is_valid()) {
		body->set_mesh(shared_body);
		_lap("body mesh (shared)");
	} else {
		body->set_mesh(with_face_shapes(body->get_mesh(), base + String("body.glb")));
		_lap("load glb + face shapes");
		body->set_mesh(smooth_hip_skin(body->get_mesh(), skeleton));
		Ref<ArrayMesh> welded = HumanRig::weld_skin_seams(body->get_mesh()); // (after the smoothing, which treats the two copies of a UV-seam vertex apart: they follow the same bones, so no crack down the back when the spine twists)
		if (welded.is_valid()) {
			body->set_mesh(welded);
		}
		body_meshes()[gender] = body->get_mesh();
		_lap("hip skin smoothing");
	}

	Ref<ShaderMaterial> skin = skin_material(p_state);
	body->set_material_override(skin);
	apply_face_frame(skin, body->get_mesh());

	Array pieces;
	pieces.push_back(body);
	// underwear: the body's own skin weights, so nothing is naked under the clothes added in stage 3
	MeshInstance3D *underwear = take_mesh(base + String("underwear.glb"));
	Ref<ShaderMaterial> cloth;
	cloth.instantiate();
	cloth->set_shader(ResourceLoader::get_singleton()->load("res://shaders/human_underwear_fabric.gdshader"));
	underwear->set_material_override(cloth);
	HumanRig::attach_skinned(underwear, body, skeleton);
	pieces.push_back(underwear);
	_lap("underwear");

	// the eyes (generated) and the brows and lashes (generated on the face as the face shapes make it), rigid on the head bone
	// (the meshes depend only on the gender and the face, so avatars with the same face share them; the materials stay per avatar)
	const String face_key = vformat("%s|%s|%s|%s|%s|%s|%s|%s", gender, String(Variant(face_values)), String(p_state.get("brow_style", "_mf")), String(Variant(p_state.get("brow_height", 3.0))),
			String(Variant(p_state.get("brow_thickness", 1.0))), String(Variant(p_state.get("lash_length", 1.0))), String(Variant(p_state.get("lash_curl", 0.6))), (int64_t)body->get_mesh()->get_instance_id());
	Dictionary face = Dictionary(face_meshes().get(face_key, Dictionary()));
	if (face.is_empty()) {
		Ref<ArrayMesh> eye_mesh = HumanEyes::build_for(gender);
		face["eyes"] = eye_mesh;
		face["centres"] = eye_centres(baked(eye_mesh, face_values));
		face["body"] = baked(body->get_mesh(), face_values);
		face_meshes()[face_key] = face;
	}
	MeshInstance3D *eyes = memnew(MeshInstance3D);
	eyes->set_name("Eyes");
	eyes->set_mesh(face["eyes"]);
	eyes->set_material_override(eye_material(p_state));
	const PackedVector3Array centres = face["centres"];
	HumanRig::attach_rigid(eyes, skeleton, HEAD_BONE);
	pieces.push_back(eyes);
	Ref<ArrayMesh> face_body = face["body"];
	set_eye_centre(skin, centres);
	const Array face_pieces = face_hair(p_state, gender, face_body, centres, face);
	for (int i = 0; i < face_pieces.size(); i++) {
		MeshInstance3D *piece = Object::cast_to<MeshInstance3D>((Object *)face_pieces[i]);
		HumanRig::attach_rigid(piece, skeleton, HEAD_BONE);
		pieces.push_back(piece);
	}

	_lap("eyes, brows, lashes");
	Dictionary the_outfit = outfit(p_state, gender, body, skeleton, underwear);
	_lap("outfit");
	pieces.append_array(the_outfit["pieces"]);
	root->set_meta("human_outfit", the_outfit["name"]);
	root->set_meta("human_footwear_lift", the_outfit["lift"]); // (metres the wearer stands above the ground in these shoes: ClothSetup.footwear_lift)

	// the head hair: grown here (the avatar is whole when this returns), or on a worker thread while the avatar is already in use (`hair_async`: it appears a few seconds later)
	const Dictionary hair_params = _hair_params(p_state, gender, p_hair_lod);
	if (!hair_params.is_empty()) {
		const Transform3D head_rest = skeleton->get_bone_global_rest(skeleton->find_bone(HEAD_BONE)); // (before the shapes move the rest: the hair is grown on the unshaped head)
		HumanAvatarHairJob *hair_job = memnew(HumanAvatarHairJob);
		hair_job->set_name("HairJob");
		hair_job->setup(p_state, hair_params, face_body, skin, skeleton, head_rest);
		root->add_child(hair_job);
		if (p_hair_async) {
			hair_job->start();
		} else {
			hair_job->finish_now();
		}
	}

	_lap("head hair");
	// the six body shapes: the skeleton's rest follows them (HumanRig), the meshes show them; the face shapes only on the meshes
	Ref<HumanRig> rig;
	rig.instantiate();
	if (!rig->setup(skeleton, pieces, HumanRig::load_data(rig_json))) {
		UtilityFunctions::push_error("HumanAvatar: HumanRig.setup failed");
	}
	const Dictionary weights = HumanRig::shape_weights((double)p_state.get("height", 0.0), (double)p_state.get("weight", 0.0), (double)p_state.get("muscle", 0.0));
	const Array weight_keys = weights.keys();
	const Array face_keys = face_values.keys();
	for (int i = 0; i < pieces.size(); i++) {
		MeshInstance3D *piece = Object::cast_to<MeshInstance3D>((Object *)pieces[i]);
		for (int k = 0; k < weight_keys.size(); k++) {
			const int index = piece->find_blend_shape_by_name(StringName(String(weight_keys[k])));
			if (index >= 0) {
				piece->set_blend_shape_value(index, (double)weights[weight_keys[k]]);
			}
		}
		for (int k = 0; k < face_keys.size(); k++) {
			const int face_index = piece->find_blend_shape_by_name(StringName(String(face_keys[k])));
			if (face_index >= 0) {
				piece->set_blend_shape_value(face_index, (double)face_values[face_keys[k]]);
			}
		}
	}
	rig->apply(weights);
	KneeCorrective *knees = memnew(KneeCorrective); // (the volume a deep knee bend loses to the skinning: blend shapes on the legs' meshes, driven by how far each knee is bent)
	knees->set_name("KneeCorrective");
	root->add_child(knees);
	knees->setup(skeleton, pieces);
	ArmClearance *arms = memnew(ArmClearance); // (arms stay out of the pelvis, the legs and the lower torso in any animation: a modifier on the skeleton, so it runs after the clip)
	arms->set_name("ArmClearance");
	skeleton->add_child(arms);
	root->set_meta(META_RIG, rig);
	root->set_meta("human_gender", gender);
	_lap("rig + shapes");
	const Array outfit_pieces = the_outfit["pieces"];
	if (p_simulate_cloth && outfit_pieces.size() > 0 && RenderingServer::get_singleton()->get_rendering_device() != nullptr) {
		simulate_cloth(root, skeleton, body, the_outfit);
		_lap("cloth setup");
	}
	return root;
}

// One HumanHair build (the head hair and the beard together) from the saved style: the editor's own parameters (human_body_lab.gd _rebuild_hair_now) at the
// game's level of detail, with the hair shader's saved colours. Returns {} for a character saved without a hair style (bald).
Dictionary HumanAvatar::_hair_params(const Dictionary &p_state, const String &p_gender, int p_hair_lod) {
	if (g_build_without_head_hair) {
		return Dictionary();
	}
	if (Variant(p_state.get("hair_style", Variant())).get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	const int lod = CLAMP(p_hair_lod, 0, 2);
	const HairLod lod_row = HAIR_LODS[lod];
	Dictionary params = HumanHair::default_params();
	params["beard_length"] = 0.0;
	params["extras"] = 0.0;
	params["locks"] = 4200;
	const Dictionary style = p_state["hair_style"];
	const Array style_keys = style.keys();
	for (int i = 0; i < style_keys.size(); i++) {
		params[style_keys[i]] = style[style_keys[i]];
	}
	if (Variant(p_state.get("hair_zones", Variant())).get_type() == Variant::DICTIONARY && !Dictionary(p_state["hair_zones"]).is_empty()) {
		params["zones"] = Dictionary(p_state["hair_zones"]).duplicate(true);
	}
	params["eye_drop"] = HumanHair::default_params_for(p_gender)["eye_drop"];
	const double wet = p_state.get("wet", 0.0);
	params["wet"] = wet;
	double scalp_layer = p_state.get("scalp_layer", 1.0);
	if (lod > 0) {
		const int cap = lod_row.points;
		const int own = (int)params.get(StringName("points"), 0);
		params[StringName("points")] = own < 3 ? cap : std::min(own, cap);
		params[StringName("strand_width")] = (double)params.get(StringName("strand_width"), 0.0004) * lod_row.width;
		params[StringName("lock_share")] = std::pow(lod_row.share, 0.4);
		if (!lod_row.beard) {
			params[StringName("beard")] = 0.0;
		}
		params[StringName("wisps")] = (double)params.get(StringName("wisps"), 0.0) * lod_row.wisps;
		scalp_layer = std::fmax(scalp_layer, 1.0);
	}
	params[StringName("beard")] = (double)params.get(StringName("beard_length"), 0.0) > 0.00005 ? 1.0 : 0.0;
	if (p_gender == "Female") {
		params[StringName("beard")] = 0.0;
	}
	if (lod > 0 && !lod_row.beard) {
		params[StringName("beard")] = 0.0;
	}
	// hairs per lock: the editor learns it by rebuilding until the count meets the target; here the first estimate (real hairs = locks x share x strands x about 0.58)
	const int target = (int)p_state.get("target_hairs", (int)DEFAULT_TARGET_HAIRS);
	if ((int)params.get(StringName("strands"), 0) > 8) {
		const double locks = (double)params.get(StringName("locks"), 4200) * (double)params.get(StringName("lock_share"), 1.0);
		params[StringName("strands")] = CLAMP((int)std::round((double)target * lod_row.share / (std::fmax(locks, 1.0) * 0.58)), 3, 96);
	}
	params["scalp_layer_used"] = scalp_layer; // (not a hair parameter: carried to the material)
	return params;
}

// The hair's node: its mesh and material, from the grown arrays.
MeshInstance3D *HumanAvatar::_hair_piece(const Dictionary &p_state, const Dictionary &p_params, const Ref<ArrayMesh> &p_mesh, const Ref<ShaderMaterial> &p_skin) {
	const double scalp_layer = p_params.get("scalp_layer_used", 1.0);
	const double wet = p_state.get("wet", 0.0);
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(ResourceLoader::get_singleton()->load("res://shaders/human_hair.gdshader"));
	const Color colour = Variant(p_state.get("hair_color", Variant())).get_type() == Variant::COLOR ? Color(p_state["hair_color"]) : Color(0.15f, 0.09f, 0.05f);
	material->set_shader_parameter("hair_color", colour);
	material->set_shader_parameter("scalp_layer", scalp_layer);
	material->set_shader_parameter("density", (double)p_state.get("hair_density", 1.0));
	if (Variant(p_state.get("tip_color", Variant())).get_type() == Variant::COLOR) {
		material->set_shader_parameter("tip_color", p_state["tip_color"]);
	}
	material->set_shader_parameter("tip_mix", (double)p_state.get("tip_mix", 0.0));
	if (p_state.has("shine")) {
		material->set_shader_parameter("shine", (double)p_state["shine"]);
	}
	material->set_shader_parameter("wet", wet);
	material->set_shader_parameter("hair_grey", (double)p_state.get("hair_grey", 0.0));
	if ((double)p_state.get("beard_grey", 0.0) > 0.0) {
		material->set_shader_parameter("beard_grey", (double)p_state["beard_grey"]);
	}
	if ((double)p_state.get("beard_ginger", 0.0) > 0.0) {
		material->set_shader_parameter("beard_ginger", (double)p_state["beard_ginger"]);
	}
	material->set_shader_parameter("single_hairs", (int)p_params.get(StringName("strands"), 0) > 0);
	MeshInstance3D *piece = memnew(MeshInstance3D);
	piece->set_name("Hair");
	piece->set_mesh(p_mesh);
	piece->set_material_override(material);
	piece->set_visibility_range_end((float)HAIR_VISIBLE_RANGE); // (hair by distance: beyond this the head is bare; the skin already darkens under the hair, so a far head reads right)
	piece->set_visibility_range_end_margin(4.0f);
	piece->set_visibility_range_fade_mode(GeometryInstance3D::VISIBILITY_RANGE_FADE_DISABLED);
	piece->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF); // (measured: the strands in the sun's shadow maps were ~40% of the hair's GPU cost)
	upload_scalp(p_skin, p_mesh, colour);
	return piece;
}

// ---------------------------------------------------------------------------------------------------------
// HairJob

void HumanAvatarHairJob::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_grow"), &HumanAvatarHairJob::_grow);
}

void HumanAvatarHairJob::setup(const Dictionary &p_state, const Dictionary &p_params, const Ref<ArrayMesh> &p_face_body, const Ref<ShaderMaterial> &p_skin, Skeleton3D *p_skeleton, const Transform3D &p_head_rest) {
	state = p_state;
	params = p_params;
	skin = p_skin;
	skeleton_id = p_skeleton != nullptr ? ObjectID(p_skeleton->get_instance_id()) : ObjectID();
	head_rest = p_head_rest;
	body = HumanHair::prepare(p_face_body); // (main thread: it reads the mesh)
	set_process(false);
}

void HumanAvatarHairJob::start() {
	task = WorkerThreadPool::get_singleton()->add_task(callable_mp(this, &HumanAvatarHairJob::_grow), false, "head hair");
	set_process(true);
}

void HumanAvatarHairJob::_grow() {
	built = HumanHair::build_arrays(body, params);
}

void HumanAvatarHairJob::_process(double p_delta) {
	if (task >= 0 && WorkerThreadPool::get_singleton()->is_task_completed(task)) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task);
		task = -1;
		_attach();
		queue_free();
	}
}

void HumanAvatarHairJob::finish_now() {
	_grow();
	_attach();
	queue_free();
}

void HumanAvatarHairJob::_attach() {
	Ref<ArrayMesh> mesh = HumanHair::make_mesh(built);
	built = Dictionary();
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(ObjectDB::get_instance(skeleton_id));
	if (mesh.is_null() || skeleton == nullptr) {
		return;
	}
	MeshInstance3D *piece = HumanAvatar::_hair_piece(state, params, mesh, skin);
	BoneAttachment3D *attachment = memnew(BoneAttachment3D);
	attachment->set_name("HairAttachment");
	attachment->set_bone_name(HEAD_BONE);
	skeleton->add_child(attachment);
	piece->set_transform(head_rest.affine_inverse()); // (the hair's vertices are in the skeleton's space as it was grown; the bone brings them along)
	attachment->add_child(piece);
	HumanAvatar::_lap("hair attached");
}

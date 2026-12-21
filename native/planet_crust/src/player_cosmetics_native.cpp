#include "player_cosmetics_native.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/base_material3d.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/object.hpp>

#include <cmath>

using namespace godot;

namespace {

const char *const FEMALE_DIR = "res://assets/models/imported_characters/402453fc-7d0e-4139-9cb0-f2dbe6276161/";
const char *const MALE_DIR = "res://assets/models/imported_characters/8bcc06df-6c6e-42f0-b2c1-5f37ccf2b28b/";
const char *const HAIR_DIR = "res://assets/models/universal_base_characters/hairstyles/";

struct BodyData {
	const char *kind;
	const char *dir;
	const char *mesh_name;
	const char *base_texture;
};
const BodyData *body_data(const String &p_kind) {
	static const BodyData *table = nullptr;
	static BodyData storage[2];
	static String female_texture, male_texture;
	if (table == nullptr) {
		female_texture = String(FEMALE_DIR) + "T_Superhero_Female_Light_BaseColor.png";
		male_texture = String(MALE_DIR) + "T_Superhero_Male_Light_BaseColor.png";
		storage[0] = { "custom_superhero_female_fullbody", FEMALE_DIR, "Superhero_Female", nullptr };
		storage[1] = { "custom_superhero_male_fullbody", MALE_DIR, "SuperHero_Male", nullptr };
		table = storage;
	}
	if (p_kind == "custom_superhero_female_fullbody") {
		return &storage[0];
	}
	if (p_kind == "custom_superhero_male_fullbody") {
		return &storage[1];
	}
	return nullptr;
}
String base_texture_of(const BodyData *p_data) {
	return String(p_data->dir) + (String(p_data->kind).contains("female") ? "T_Superhero_Female_Light_BaseColor.png" : "T_Superhero_Male_Light_BaseColor.png");
}

// The pack's only shipped eye art is T_Eye_Brown.png; the other iris colours are generated variants of it.
String eye_suffix(const String &p_id) {
	if (p_id == "blue") {
		return "Blue";
	}
	if (p_id == "green") {
		return "Green";
	}
	if (p_id == "gray") {
		return "Gray";
	}
	if (p_id == "hazel") {
		return "Hazel";
	}
	return "Brown";
}

// The pack's "Light" / "Dark" textures differ only in outfit colour, so tones are approximated by tinting the one base texture ("tan" = no tint).
Color skin_tint(const String &p_id) {
	if (p_id == "caramel") {
		return Color(0.82f, 0.68f, 0.56f);
	}
	if (p_id == "brown") {
		return Color(0.62f, 0.48f, 0.38f);
	}
	if (p_id == "deep") {
		return Color(0.42f, 0.31f, 0.24f);
	}
	return Color(1, 1, 1);
}

Color hair_tint(const String &p_id) {
	if (p_id == "black") {
		return Color(0.05f, 0.045f, 0.045f);
	}
	if (p_id == "dark_brown") {
		return Color(0.22f, 0.14f, 0.09f);
	}
	if (p_id == "brown") {
		return Color(0.4f, 0.26f, 0.15f);
	}
	if (p_id == "blonde") {
		return Color(0.82f, 0.68f, 0.42f);
	}
	if (p_id == "auburn") {
		return Color(0.45f, 0.16f, 0.09f);
	}
	if (p_id == "gray") {
		return Color(0.75f, 0.75f, 0.75f);
	}
	return Color(1, 1, 1);
}

// Hair_Buns / Hair_BuzzedFemale are excluded (different scale / axis convention, not yet tuned).
String hair_path(const String &p_id) {
	static const char *const ids[6] = { "long", "simple_parted", "buzzed", "beard", "eyebrows_regular", "eyebrows_female" };
	static const char *const files[6] = { "Hair_Long.gltf", "Hair_SimpleParted.gltf", "Hair_Buzzed.gltf", "Hair_Beard.gltf", "Eyebrows_Regular.gltf", "Eyebrows_Female.gltf" };
	for (int i = 0; i < 6; i++) {
		if (p_id == ids[i]) {
			return String(HAIR_DIR) + files[i];
		}
	}
	return String();
}

// Each hairstyle mesh is baked against one specific body's Head-bone rest position; on the other body it needs an extra vertical nudge.
double hair_y_correction(const String &p_kind, const String &p_id) {
	if (p_kind == "custom_superhero_male_fullbody") {
		if (p_id == "long") {
			return 0.05;
		}
		if (p_id == "eyebrows_female") {
			return 0.03;
		}
	} else if (p_kind == "custom_superhero_female_fullbody") {
		if (p_id == "buzzed") {
			return -0.03;
		}
		if (p_id == "simple_parted") {
			return -0.05;
		}
		if (p_id == "eyebrows_regular") {
			return -0.04;
		}
	}
	return 0.0;
}

void set_albedo_color_all(MeshInstance3D *p_mesh_instance, const Color &p_color) {
	if (p_mesh_instance->get_mesh().is_null()) {
		return;
	}
	for (int i = 0; i < p_mesh_instance->get_mesh()->get_surface_count(); i++) {
		BaseMaterial3D *material = Object::cast_to<BaseMaterial3D>(p_mesh_instance->get_active_material(i).ptr());
		if (material != nullptr) {
			material->set_albedo(p_color);
		}
	}
}

Variant apply_one(Skeleton3D *p_skeleton, const StringName &p_head_bone, const String &p_kind_id, const String &p_attachment_id, const String &p_hair_color_id, const Variant &p_current) {
	if (p_current.get_type() == Variant::OBJECT) {
		Object *current = p_current;
		if (current != nullptr && ObjectDB::get_instance(current->get_instance_id()) != nullptr) {
			if (BoneAttachment3D *old = Object::cast_to<BoneAttachment3D>(current)) {
				old->queue_free();
			}
		}
	}
	const int bone_idx = p_skeleton->find_bone(String(p_head_bone));
	if (body_data(p_kind_id) == nullptr || bone_idx < 0) {
		return Variant();
	}
	const String path = hair_path(p_attachment_id);
	if (path.is_empty()) {
		return Variant();
	}
	const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(path);
	if (scene.is_null()) {
		return Variant();
	}
	Node3D *instance = Object::cast_to<Node3D>(scene->instantiate());
	if (instance == nullptr) {
		return Variant();
	}
	const Color tint = hair_tint(p_hair_color_id);
	const TypedArray<Node> meshes = instance->find_children("*", "MeshInstance3D", true, false);
	for (int i = 0; i < meshes.size(); i++) {
		set_albedo_color_all(Object::cast_to<MeshInstance3D>((Object *)meshes[i]), tint);
	}
	BoneAttachment3D *attachment = memnew(BoneAttachment3D);
	attachment->set_bone_name(String(p_head_bone));
	p_skeleton->add_child(attachment);
	// The attachment mesh is baked in world-space matching the body's rest pose, not local to the bone; re-expressing it in the bone's rest-relative space lets BoneAttachment3D
	// carry it correctly through animated poses too, not just cancel translation at rest.
	const double correction_y = hair_y_correction(p_kind_id, p_attachment_id);
	instance->set_transform(p_skeleton->get_bone_global_rest(bone_idx).affine_inverse() * Transform3D(Basis(), Vector3(0, (real_t)correction_y, 0)));
	attachment->add_child(instance);
	return attachment;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------
// PlayerBodyCosmetics

void PlayerBodyCosmetics::_bind_methods() {
	ClassDB::bind_static_method("PlayerBodyCosmetics", D_METHOD("apply_skin_tone", "character", "kind_id", "skin_tone_id"), &PlayerBodyCosmetics::apply_skin_tone);
	ClassDB::bind_static_method("PlayerBodyCosmetics", D_METHOD("apply_eye_color", "character", "kind_id", "eye_color_id"), &PlayerBodyCosmetics::apply_eye_color);
	ClassDB::bind_static_method("PlayerBodyCosmetics",
			D_METHOD("apply_head_attachments", "skeleton", "head_bone", "kind_id", "hair_id", "facial_hair_id", "eyebrows_id", "hair_color_id", "existing"),
			&PlayerBodyCosmetics::apply_head_attachments);
}

void PlayerBodyCosmetics::apply_skin_tone(Node3D *p_character, const String &p_kind_id, const String &p_skin_tone_id) {
	const BodyData *data = body_data(p_kind_id);
	if (data == nullptr || p_character == nullptr) {
		return;
	}
	MeshInstance3D *mesh_instance = Object::cast_to<MeshInstance3D>(p_character->find_child(data->mesh_name, true, false));
	if (mesh_instance == nullptr || mesh_instance->get_mesh().is_null()) {
		return;
	}
	const Ref<Texture2D> texture = ResourceLoader::get_singleton()->load(base_texture_of(data));
	const Color tint = skin_tint(p_skin_tone_id);
	for (int i = 0; i < mesh_instance->get_mesh()->get_surface_count(); i++) {
		BaseMaterial3D *material = Object::cast_to<BaseMaterial3D>(mesh_instance->get_active_material(i).ptr());
		if (material != nullptr) {
			material->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, texture);
			material->set_albedo(tint);
		}
	}
}

void PlayerBodyCosmetics::apply_eye_color(Node3D *p_character, const String &p_kind_id, const String &p_eye_color_id) {
	const BodyData *data = body_data(p_kind_id);
	if (data == nullptr || p_character == nullptr) {
		return;
	}
	MeshInstance3D *mesh_instance = Object::cast_to<MeshInstance3D>(p_character->find_child("Eyes", true, false));
	if (mesh_instance == nullptr || mesh_instance->get_mesh().is_null()) {
		return;
	}
	const Ref<Texture2D> texture = ResourceLoader::get_singleton()->load(String(data->dir) + "T_Eye_" + eye_suffix(p_eye_color_id) + ".png");
	for (int i = 0; i < mesh_instance->get_mesh()->get_surface_count(); i++) {
		BaseMaterial3D *material = Object::cast_to<BaseMaterial3D>(mesh_instance->get_active_material(i).ptr());
		if (material != nullptr) {
			material->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, texture);
		}
	}
}

Dictionary PlayerBodyCosmetics::apply_head_attachments(Skeleton3D *p_skeleton, const StringName &p_head_bone, const String &p_kind_id, const String &p_hair_id,
		const String &p_facial_hair_id, const String &p_eyebrows_id, const String &p_hair_color_id, const Dictionary &p_existing) {
	// The imported body ships its own permanently-visible, never-tinted "Eyebrows" sibling mesh: it showed through as a second, uncoloured eyebrow. Removing it once is the fix.
	Node *builtin = p_skeleton->find_child("Eyebrows", true, false);
	if (builtin != nullptr) {
		builtin->queue_free();
	}
	Dictionary result;
	result["hair"] = apply_one(p_skeleton, p_head_bone, p_kind_id, p_hair_id, p_hair_color_id, p_existing.get("hair", Variant()));
	result["facial_hair"] = apply_one(p_skeleton, p_head_bone, p_kind_id, p_facial_hair_id, p_hair_color_id, p_existing.get("facial_hair", Variant()));
	result["eyebrows"] = apply_one(p_skeleton, p_head_bone, p_kind_id, p_eyebrows_id, p_hair_color_id, p_existing.get("eyebrows", Variant()));
	return result;
}

// ---------------------------------------------------------------------------------------------------------
// PlayerSkeletonDebugVisualizer
// Draws a distinctly-coloured ribbon from every bone to its parent, redrawn every frame from the *current* pose (after animation and every other modifier have run: reading
// get_bone_global_pose() from inside a modifier's own _process_modification sees the live, fully-corrected pose). The mesh renders with depth test disabled, so the bones show up
// through the character's own mesh.

namespace {
constexpr double HUE_STEP = 0.6180339887; // golden-ratio hue step: consecutive bone indices land on visually distinct hues
constexpr double LINE_WIDTH = 0.008; // Forward+ draws GL lines 1 px wide whatever the material says, so each bone is a camera-facing ribbon of a real world-space width
} // namespace

void PlayerSkeletonDebugVisualizer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_mesh_instance"), &PlayerSkeletonDebugVisualizer::get_mesh_instance);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "mesh_instance", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_mesh_instance");
}

void PlayerSkeletonDebugVisualizer::_ready() {
	_immediate_mesh.instantiate();
	mesh_instance = memnew(MeshInstance3D);
	mesh_instance->set_name("SkeletonDebugLines");
	mesh_instance->set_mesh(_immediate_mesh);
	// World-space vertices are fed directly each frame, so this node's own transform should never move it: top_level plus the scene origin makes local and world space the same.
	mesh_instance->set_as_top_level(true);
	mesh_instance->set_visible(false);
	Ref<StandardMaterial3D> mat;
	mat.instantiate();
	mat->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	mat->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	mat->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
	// Each quad's winding depends on the camera-relative side vector, so it is not consistently front-facing: culling is off.
	mat->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
	mesh_instance->set_material_override(mat);
	// A plain child of this modifier: it is freed along with it (e.g. when swap_character() frees the old character subtree).
	add_child(mesh_instance);
	mesh_instance->set_global_transform(Transform3D());
}

void PlayerSkeletonDebugVisualizer::_process_modification_with_delta(double p_delta) {
	if (mesh_instance == nullptr || !mesh_instance->is_visible()) {
		return;
	}
	Skeleton3D *skel = get_skeleton();
	if (skel == nullptr) {
		return;
	}
	Camera3D *camera = get_viewport() != nullptr ? get_viewport()->get_camera_3d() : nullptr;
	if (camera == nullptr) {
		return;
	}
	const Vector3 cam_pos = camera->get_global_position();
	const Transform3D to_world = skel->get_global_transform();
	_immediate_mesh->clear_surfaces();
	_immediate_mesh->surface_begin(Mesh::PRIMITIVE_TRIANGLES);
	for (int bone_idx = 0; bone_idx < skel->get_bone_count(); bone_idx++) {
		const int parent_idx = skel->get_bone_parent(bone_idx);
		if (parent_idx < 0) {
			continue;
		}
		const Vector3 bone_pos = to_world.xform(skel->get_bone_global_pose(bone_idx).origin);
		const Vector3 parent_pos = to_world.xform(skel->get_bone_global_pose(parent_idx).origin);
		const Color color = Color::from_hsv((real_t)std::fmod((double)bone_idx * HUE_STEP, 1.0), 0.85f, 1.0f);
		_add_ribbon_segment(parent_pos, bone_pos, cam_pos, color);
	}
	_immediate_mesh->surface_end();
}

// Two triangles forming a thin quad between `a` and `b`, offset sideways by half LINE_WIDTH along an axis perpendicular to both the segment and the direction to the camera:
// facing the camera, like a classic billboarded line.
void PlayerSkeletonDebugVisualizer::_add_ribbon_segment(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_cam_pos, const Color &p_color) {
	Vector3 segment_dir = p_b - p_a;
	if (segment_dir.is_zero_approx()) {
		return;
	}
	segment_dir = segment_dir.normalized();
	const Vector3 view_dir = ((p_a + p_b) * 0.5f - p_cam_pos).normalized();
	Vector3 side = segment_dir.cross(view_dir);
	if (side.length_squared() < 0.0001f) {
		side = segment_dir.cross(Vector3(0, 1, 0));
	}
	side = side.normalized() * (real_t)(LINE_WIDTH * 0.5);
	const Vector3 a0 = p_a - side;
	const Vector3 a1 = p_a + side;
	const Vector3 b0 = p_b - side;
	const Vector3 b1 = p_b + side;
	_immediate_mesh->surface_set_color(p_color);
	_immediate_mesh->surface_add_vertex(a0);
	_immediate_mesh->surface_add_vertex(b0);
	_immediate_mesh->surface_add_vertex(b1);
	_immediate_mesh->surface_add_vertex(a0);
	_immediate_mesh->surface_add_vertex(b1);
	_immediate_mesh->surface_add_vertex(a1);
}

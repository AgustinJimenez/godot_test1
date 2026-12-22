#include "character_editor_leaves_native.h"

#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/base_material3d.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/geometry3d.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/core/class_db.hpp>

#include <cmath>
#include <vector>

using namespace godot;

namespace {

const Vector3 TARGET_EDIT_POSITION(0.0, 0.1, 0.0);
const Vector3 TARGET_COMPARE_POSITION(-0.35, 0.1, 0.0);
const Vector3 RAW_COMPARE_POSITION(0.65, 0.0, 0.0);
const double SWIM_PREVIEW_HEIGHT = 1.35;

Variant segment_hit(const Vector3 &p_from, const Vector3 &p_to, const Array &p_tri) {
	return Geometry3D::get_singleton()->segment_intersects_triangle(p_from, p_to, p_tri[0], p_tri[1], p_tri[2]);
}

AABB triangle_box(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c) {
	return AABB(p_a, Vector3()).expand(p_b).expand(p_c);
}

} // namespace

// ---- triangles --------------------------------------------------------------------------------------------------------------------------------------------------

void MeshPenetrationGeometry::_bind_methods() {
	const StringName cls = get_class_static();
	ClassDB::bind_static_method(cls, D_METHOD("triangles_aabb", "triangles"), &MeshPenetrationGeometry::triangles_aabb);
	ClassDB::bind_static_method(cls, D_METHOD("unique_triangle_vertices", "triangles"), &MeshPenetrationGeometry::unique_triangle_vertices);
	ClassDB::bind_static_method(cls, D_METHOD("point_inside_triangles", "point", "triangles", "ray_length"), &MeshPenetrationGeometry::point_inside_triangles);
	ClassDB::bind_static_method(cls, D_METHOD("triangle_intersection_point", "tri_a", "tri_b"), &MeshPenetrationGeometry::triangle_intersection_point);
	ClassDB::bind_static_method(cls, D_METHOD("raycast_mesh_surface", "triangles", "ray_origin", "ray_direction", "max_distance"), &MeshPenetrationGeometry::raycast_mesh_surface);
	ClassDB::bind_static_method(cls, D_METHOD("collect_mesh_triangles", "node", "out", "filter_aabb", "use_filter"), &MeshPenetrationGeometry::collect_mesh_triangles);
	ClassDB::bind_static_method(cls, D_METHOD("append_mesh_triangles", "mesh", "xform", "out", "filter_aabb", "use_filter"), &MeshPenetrationGeometry::append_mesh_triangles);
}

AABB MeshPenetrationGeometry::triangles_aabb(const Array &p_triangles) {
	AABB result;
	bool any = false;
	for (int64_t t = 0; t < p_triangles.size(); t++) {
		const Array tri = p_triangles[t];
		for (int64_t i = 0; i < tri.size(); i++) {
			if (!any) {
				result = AABB(tri[i], Vector3());
				any = true;
			} else {
				result = result.expand(tri[i]);
			}
		}
	}
	return result;
}

// Deduplicates to a tenth of a millimetre: triangles sharing a vertex would otherwise cast many redundant rays for the same point.
Array MeshPenetrationGeometry::unique_triangle_vertices(const Array &p_triangles) {
	Dictionary seen;
	Array unique;
	for (int64_t t = 0; t < p_triangles.size(); t++) {
		const Array tri = p_triangles[t];
		for (int64_t i = 0; i < tri.size(); i++) {
			const Vector3 point = tri[i];
			const Vector3i key((int32_t)Math::round((double)point.x * 10000.0), (int32_t)Math::round((double)point.y * 10000.0), (int32_t)Math::round((double)point.z * 10000.0));
			if (!seen.has(key)) {
				seen[key] = true;
				unique.append(point);
			}
		}
	}
	return unique;
}

// Even-odd ray casting; the direction is deliberately not axis-aligned.
bool MeshPenetrationGeometry::point_inside_triangles(const Vector3 &p_point, const Array &p_triangles, double p_ray_length) {
	const Vector3 end = p_point + Vector3(1.0, 0.31, 0.17).normalized() * (real_t)p_ray_length;
	int64_t crossings = 0;
	for (int64_t t = 0; t < p_triangles.size(); t++) {
		if (segment_hit(p_point, end, p_triangles[t]).get_type() != Variant::NIL) {
			crossings++;
		}
	}
	return crossings % 2 == 1;
}

// The point where two triangles cross, or null: every edge of each against the other's face.
Variant MeshPenetrationGeometry::triangle_intersection_point(const Array &p_a, const Array &p_b) {
	for (int i = 0; i < 3; i++) {
		const Variant hit = segment_hit(p_a[i], p_a[(i + 1) % 3], p_b);
		if (hit.get_type() != Variant::NIL) {
			return hit;
		}
	}
	for (int i = 0; i < 3; i++) {
		const Variant hit = segment_hit(p_b[i], p_b[(i + 1) % 3], p_a);
		if (hit.get_type() != Variant::NIL) {
			return hit;
		}
	}
	return Variant();
}

// The closest hit along the ray, or null. A box test rejects most triangles before the exact one.
Variant MeshPenetrationGeometry::raycast_mesh_surface(const Array &p_triangles, const Vector3 &p_origin, const Vector3 &p_direction, double p_max_distance) {
	const Vector3 end = p_origin + p_direction.normalized() * (real_t)p_max_distance;
	Variant closest;
	double closest_squared = INFINITY;
	for (int64_t t = 0; t < p_triangles.size(); t++) {
		const Array tri = p_triangles[t];
		if (!triangle_box(tri[0], tri[1], tri[2]).intersects_segment(p_origin, end)) {
			continue;
		}
		const Variant hit = segment_hit(p_origin, end, tri);
		if (hit.get_type() == Variant::NIL) {
			continue;
		}
		const double squared = p_origin.distance_squared_to(hit);
		if (squared < closest_squared) {
			closest_squared = squared;
			closest = hit;
		}
	}
	return closest;
}

void MeshPenetrationGeometry::collect_mesh_triangles(Node *p_node, Array p_out, const AABB &p_filter, bool p_use_filter) {
	ERR_FAIL_NULL(p_node);
	MeshInstance3D *instance = Object::cast_to<MeshInstance3D>(p_node);
	if (instance != nullptr && instance->get_mesh().is_valid()) {
		append_mesh_triangles(instance->get_mesh(), instance->get_global_transform(), p_out, p_filter, p_use_filter);
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		collect_mesh_triangles(p_node->get_child(i), p_out, p_filter, p_use_filter);
	}
}

void MeshPenetrationGeometry::append_mesh_triangles(const Ref<Mesh> &p_mesh, const Transform3D &p_xform, Array p_out, const AABB &p_filter, bool p_use_filter) {
	ERR_FAIL_COND(p_mesh.is_null());
	for (int surface = 0; surface < p_mesh->get_surface_count(); surface++) {
		const Array arrays = p_mesh->surface_get_arrays(surface);
		const PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
		const bool indexed = arrays[Mesh::ARRAY_INDEX].get_type() != Variant::NIL;
		const PackedInt32Array indices = indexed ? (PackedInt32Array)arrays[Mesh::ARRAY_INDEX] : PackedInt32Array();
		const int64_t count = indexed ? indices.size() / 3 : verts.size() / 3;
		for (int64_t t = 0; t < count; t++) {
			const Vector3 a = p_xform.xform(verts[indexed ? indices[t * 3] : t * 3]);
			const Vector3 b = p_xform.xform(verts[indexed ? indices[t * 3 + 1] : t * 3 + 1]);
			const Vector3 c = p_xform.xform(verts[indexed ? indices[t * 3 + 2] : t * 3 + 2]);
			if (p_use_filter && !triangle_box(a, b, c).intersects(p_filter)) {
				continue;
			}
			p_out.append(Array::make(a, b, c));
		}
	}
}

// ---- materials --------------------------------------------------------------------------------------------------------------------------------------------------

void CharacterImportMaterialFixups::_bind_methods() {
	const StringName cls = get_class_static();
	ClassDB::bind_static_method(cls, D_METHOD("disable_mesh_transparency", "meshes"), &CharacterImportMaterialFixups::disable_mesh_transparency);
	ClassDB::bind_static_method(cls, D_METHOD("fix_unwired_textures", "meshes", "model_path"), &CharacterImportMaterialFixups::fix_unwired_textures);
	ClassDB::bind_static_method(cls, D_METHOD("linear_texture_from_image", "image"), &CharacterImportMaterialFixups::linear_texture_from_image);
	ClassDB::bind_static_method(cls, D_METHOD("invert_image_values", "image"), &CharacterImportMaterialFixups::invert_image_values);
	ClassDB::bind_static_method(cls, D_METHOD("classify_texture_role", "image"), &CharacterImportMaterialFixups::classify_texture_role);
}

// Session imports come in with transparency wrongly on (alpha in the source texture): the whole character showed through.
void CharacterImportMaterialFixups::disable_mesh_transparency(const TypedArray<MeshInstance3D> &p_meshes) {
	for (int64_t m = 0; m < p_meshes.size(); m++) {
		MeshInstance3D *part = Object::cast_to<MeshInstance3D>((Object *)p_meshes[m]);
		for (int i = 0; i < part->get_surface_override_material_count(); i++) {
			const Ref<BaseMaterial3D> material = part->get_active_material(i);
			if (material.is_valid()) {
				material->set_transparency(BaseMaterial3D::TRANSPARENCY_DISABLED);
				Color albedo = material->get_albedo();
				albedo.a = 1.0;
				material->set_albedo(albedo);
			}
		}
	}
}

// Some imports ship normal and roughness maps as "<model>_N.png" files that no material uses. Each is classified by its pixels, not by its number.
void CharacterImportMaterialFixups::fix_unwired_textures(const TypedArray<MeshInstance3D> &p_meshes, const String &p_model_path) {
	const String dir_path = p_model_path.get_base_dir();
	const String base_name = p_model_path.get_file().get_basename();
	const Ref<DirAccess> dir = DirAccess::open(dir_path);
	if (dir.is_null()) {
		return;
	}
	PackedStringArray candidates;
	dir->list_dir_begin();
	for (String entry = dir->get_next(); !entry.is_empty(); entry = dir->get_next()) {
		const String extension = entry.get_extension().to_lower();
		if (entry.begins_with(base_name + String("_")) && (extension == "png" || extension == "jpg" || extension == "jpeg")) {
			candidates.push_back(dir_path.path_join(entry));
		}
	}
	dir->list_dir_end();
	if (candidates.is_empty()) {
		return;
	}
	Array seen;
	for (int64_t m = 0; m < p_meshes.size(); m++) {
		MeshInstance3D *part = Object::cast_to<MeshInstance3D>((Object *)p_meshes[m]);
		for (int i = 0; i < part->get_surface_override_material_count(); i++) {
			const Ref<BaseMaterial3D> material = part->get_active_material(i);
			if (material.is_null() || seen.has(material)) {
				continue;
			}
			seen.append(material);
			if (material->get_texture(BaseMaterial3D::TEXTURE_NORMAL).is_valid() && material->get_texture(BaseMaterial3D::TEXTURE_ROUGHNESS).is_valid()) {
				continue;
			}
			const Ref<Texture2D> albedo = material->get_texture(BaseMaterial3D::TEXTURE_ALBEDO);
			const String albedo_path = albedo.is_valid() ? albedo->get_path() : String();
			for (int64_t c = 0; c < candidates.size(); c++) {
				if (candidates[c] == albedo_path) {
					continue;
				}
				const Ref<Image> raw = Image::load_from_file(ProjectSettings::get_singleton()->globalize_path(candidates[c]));
				if (raw.is_null()) {
					continue;
				}
				const String role = classify_texture_role(raw);
				if (role == "normal" && material->get_texture(BaseMaterial3D::TEXTURE_NORMAL).is_null()) {
					material->set_feature(BaseMaterial3D::FEATURE_NORMAL_MAPPING, true);
					material->set_texture(BaseMaterial3D::TEXTURE_NORMAL, linear_texture_from_image(raw));
				} else if (role == "roughness" && material->get_texture(BaseMaterial3D::TEXTURE_ROUGHNESS).is_null()) {
					invert_image_values(raw);
					material->set_texture(BaseMaterial3D::TEXTURE_ROUGHNESS, linear_texture_from_image(raw));
				}
			}
		}
	}
}

// Built straight from the raw image: the imported resource is sRGB-flagged, which would brighten the data maps.
Ref<ImageTexture> CharacterImportMaterialFixups::linear_texture_from_image(const Ref<Image> &p_image) {
	return ImageTexture::create_from_image(p_image);
}

// The grayscale map of these characters is a gloss map: the inverse of roughness.
void CharacterImportMaterialFixups::invert_image_values(const Ref<Image> &p_image) {
	ERR_FAIL_COND(p_image.is_null());
	if (p_image->is_compressed()) {
		p_image->decompress();
	}
	if (p_image->get_format() != Image::FORMAT_RGBA8) {
		p_image->convert(Image::FORMAT_RGBA8);
	}
	PackedByteArray data = p_image->get_data();
	uint8_t *bytes = data.ptrw();
	for (int64_t i = 0; i < data.size(); i += 4) {
		bytes[i] = 255 - bytes[i];
		bytes[i + 1] = 255 - bytes[i + 1];
		bytes[i + 2] = 255 - bytes[i + 2];
	}
	p_image->set_data(p_image->get_width(), p_image->get_height(), p_image->has_mipmaps(), p_image->get_format(), data);
}

// Normal maps are dominated by blue; roughness/AO maps are gray with real variation; anything else is left alone. Near-black and near-white pixels are not
// judged: large dark areas of a colour texture are trivially "gray".
String CharacterImportMaterialFixups::classify_texture_role(const Ref<Image> &p_image) {
	ERR_FAIL_COND_V(p_image.is_null(), "unknown");
	const int size = 24;
	const int width = p_image->get_width(), height = p_image->get_height();
	if (width < size || height < size) {
		return "unknown";
	}
	int blue = 0, colorful = 0, gray = 0, judged = 0;
	std::vector<double> luma;
	luma.reserve(size * size);
	for (int gy = 0; gy < size; gy++) {
		for (int gx = 0; gx < size; gx++) {
			const int x = (int)(((double)gx + 0.5) / size * width);
			const int y = (int)(((double)gy + 0.5) / size * height);
			const Color pixel = p_image->get_pixel(x, y);
			const double r = pixel.r, g = pixel.g, b = pixel.b;
			if (b > r + 0.12 && b > g + 0.12) {
				blue++;
			}
			const double value = MAX(r, MAX(g, b));
			const double saturation = value < 0.001 ? 0.0 : (value - MIN(r, MIN(g, b))) / value;
			if (value > 0.12 && value < 0.95) {
				judged++;
				if (saturation > 0.15) {
					colorful++;
				} else {
					gray++;
				}
			}
			luma.push_back(0.299 * r + 0.587 * g + 0.114 * b);
		}
	}
	const int total = size * size;
	if (blue > total * 0.6) {
		return "normal";
	}
	if (judged < total * 0.1 || colorful > judged * 0.1) {
		return "unknown";
	}
	double variance = 0.0;
	for (size_t i = 1; i < luma.size(); i++) {
		variance += std::abs(luma[i] - luma[i - 1]);
	}
	return gray > judged * 0.6 && variance / total > 0.01 ? "roughness" : "unknown";
}

// ---- package and slot -------------------------------------------------------------------------------------------------------------------------------------------

void CharacterAnimationPackage::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_package_id"), &CharacterAnimationPackage::get_package_id);
	ClassDB::bind_method(D_METHOD("set_package_id", "value"), &CharacterAnimationPackage::set_package_id);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "package_id"), "set_package_id", "get_package_id");
	ClassDB::bind_method(D_METHOD("get_display_name"), &CharacterAnimationPackage::get_display_name);
	ClassDB::bind_method(D_METHOD("set_display_name", "value"), &CharacterAnimationPackage::set_display_name);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "display_name"), "set_display_name", "get_display_name");
	ClassDB::bind_method(D_METHOD("get_source_paths"), &CharacterAnimationPackage::get_source_paths);
	ClassDB::bind_method(D_METHOD("set_source_paths", "value"), &CharacterAnimationPackage::set_source_paths);
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "source_paths"), "set_source_paths", "get_source_paths");
}

#define SLOT_PROPERTY(TYPE, NAME)                                                                          \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &CharacterEditorAttachmentSlot::get_##NAME);              \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &CharacterEditorAttachmentSlot::set_##NAME);     \
	ADD_PROPERTY(PropertyInfo(TYPE, #NAME, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_" #NAME, "get_" #NAME);

void CharacterEditorAttachmentSlot::_bind_methods() {
	SLOT_PROPERTY(Variant::STRING, display_name)
	SLOT_PROPERTY(Variant::STRING_NAME, role)
	SLOT_PROPERTY(Variant::STRING, object_path)
	SLOT_PROPERTY(Variant::STRING_NAME, bone_name)
	SLOT_PROPERTY(Variant::OBJECT, attachment_node)
	SLOT_PROPERTY(Variant::OBJECT, object_node)
	SLOT_PROPERTY(Variant::BOOL, visible)
	ClassDB::bind_method(D_METHOD("serialize"), &CharacterEditorAttachmentSlot::serialize);
}

#undef SLOT_PROPERTY

Dictionary CharacterEditorAttachmentSlot::serialize() const {
	Dictionary out;
	ERR_FAIL_NULL_V(object_node, out);
	const Vector3 position = object_node->get_position();
	const Vector3 rotation = object_node->get_rotation_degrees();
	out["name"] = display_name;
	out["role"] = String(role);
	out["object_scene"] = object_path;
	out["attachment_bone"] = String(bone_name);
	out["position"] = Array::make(position.x, position.y, position.z);
	out["rotation_degrees"] = Array::make(rotation.x, rotation.y, rotation.z);
	out["scale"] = object_node->get_scale().x;
	out["visible"] = visible;
	return out;
}

// ---- the raw reference ------------------------------------------------------------------------------------------------------------------------------------------

void RawAnimationComparison::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_enabled"), &RawAnimationComparison::get_enabled);
	ClassDB::bind_method(D_METHOD("set_enabled_flag", "value"), &RawAnimationComparison::set_enabled_flag);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled_flag", "get_enabled");
	ClassDB::bind_method(D_METHOD("get_has_raw_reference"), &RawAnimationComparison::get_has_raw_reference);
	ClassDB::bind_method(D_METHOD("set_has_raw_reference", "value"), &RawAnimationComparison::set_has_raw_reference);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "has_raw_reference"), "set_has_raw_reference", "get_has_raw_reference");
	ClassDB::bind_method(D_METHOD("setup", "target", "target_label", "raw_source_ual1", "raw_source_ual2"), &RawAnimationComparison::setup);
	ClassDB::bind_method(D_METHOD("set_enabled", "value", "animation_name"), &RawAnimationComparison::set_enabled);
	ClassDB::bind_method(D_METHOD("play_animation", "target_clip"), &RawAnimationComparison::play_animation);
	ClassDB::bind_method(D_METHOD("set_paused", "paused"), &RawAnimationComparison::set_paused);
	ClassDB::bind_method(D_METHOD("seek", "time"), &RawAnimationComparison::seek);
	ClassDB::bind_method(D_METHOD("get_frame_target"), &RawAnimationComparison::get_frame_target);
}

void RawAnimationComparison::setup(Node3D *p_target, Label3D *p_label, Node3D *p_ual1, Node3D *p_ual2) {
	ERR_FAIL_COND(p_target == nullptr || p_label == nullptr || p_ual1 == nullptr || p_ual2 == nullptr);
	target = p_target;
	target_label = p_label;
	source_ual1 = p_ual1;
	source_ual2 = p_ual2;
	align_reference_facing(source_ual1);
	align_reference_facing(source_ual2);
	hide_references();
	target_label->hide();
}

String RawAnimationComparison::set_enabled(bool p_value, const StringName &p_animation) {
	enabled = p_value;
	if (!enabled) {
		has_raw_reference = false;
		hide_references();
		ERR_FAIL_NULL_V(target, "Edit mode");
		target->set_position(TARGET_EDIT_POSITION);
		target_label->hide();
		set_preview_height(0.0);
		return "Edit mode";
	}
	ERR_FAIL_NULL_V(target, "");
	target_label->show();
	return play_animation(p_animation);
}

String RawAnimationComparison::play_animation(const StringName &p_clip) {
	if (!enabled) {
		return "";
	}
	const StringName raw_clip = target->call("get_animation_source_clip", p_clip);
	const StringName pack = target->call("get_animation_source_pack", p_clip);
	preview_height = String(raw_clip).begins_with("Swim_") ? SWIM_PREVIEW_HEIGHT : 0.0;
	set_preview_height(preview_height);
	Vector3 position = target->get_position();
	if (!activate_raw_source(pack)) {
		has_raw_reference = false;
		position = target->get_position();
		position.x = 0.0;
		target->set_position(position);
		target_label->set_text("MOTUSMAN - NO RAW SOURCE");
		return vformat("No raw source reference for %s", p_clip);
	}
	has_raw_reference = true;
	position = target->get_position();
	position.x = TARGET_COMPARE_POSITION.x;
	target->set_position(position);
	target_label->set_text("RETARGETED - MOTUSMAN");
	const TypedArray<StringName> libraries = source_player->get_animation_library_list();
	for (int i = 0; i < libraries.size(); i++) {
		const StringName library_name = libraries[i];
		const Ref<AnimationLibrary> library = source_player->get_animation_library(library_name);
		if (!library->has_animation(raw_clip)) {
			continue;
		}
		const String full = library_name == StringName() ? String(raw_clip) : String(library_name) + String("/") + String(raw_clip);
		source_player->play(full);
		return vformat("Comparing %s with raw %s", p_clip, raw_clip);
	}
	hide_references();
	has_raw_reference = false;
	position = target->get_position();
	position.x = 0.0;
	target->set_position(position);
	target_label->set_text("MOTUSMAN - RAW CLIP MISSING");
	return vformat("Raw animation not found: %s", raw_clip);
}

void RawAnimationComparison::set_paused(bool p_paused) {
	if (source_player == nullptr || !has_raw_reference) {
		return;
	}
	if (p_paused) {
		source_player->pause();
	} else {
		source_player->play();
	}
}

void RawAnimationComparison::seek(double p_time) {
	if (source_player != nullptr && has_raw_reference) {
		source_player->seek(p_time, true);
	}
}

Vector3 RawAnimationComparison::get_frame_target() const {
	const double center_x = ((double)TARGET_COMPARE_POSITION.x + (double)RAW_COMPARE_POSITION.x) * 0.5;
	const double center_y = preview_height > 0.0 ? preview_height : 1.05;
	return Vector3((real_t)(has_raw_reference ? center_x : 0.0), (real_t)center_y, 0.0);
}

bool RawAnimationComparison::activate_raw_source(const StringName &p_pack) {
	hide_references();
	if (p_pack == StringName("ual1")) {
		source = source_ual1;
	} else if (p_pack == StringName("ual2")) {
		source = source_ual2;
	} else {
		if (source_player != nullptr) {
			source_player->stop();
		}
		return false;
	}
	source->show();
	source_player = Object::cast_to<AnimationPlayer>(source->find_child("AnimationPlayer", true, false));
	return source_player != nullptr;
}

void RawAnimationComparison::hide_references() {
	if (source_ual1.get() != nullptr && source_ual2.get() != nullptr) {
		source_ual1->hide();
		source_ual2->hide();
	}
}

void RawAnimationComparison::set_preview_height(double p_height) {
	Vector3 position = target->get_position();
	position.y = (real_t)((double)TARGET_EDIT_POSITION.y + p_height);
	target->set_position(position);
	source_ual1->set_position(RAW_COMPARE_POSITION + Vector3(0, 1, 0) * (real_t)p_height);
	source_ual2->set_position(RAW_COMPARE_POSITION + Vector3(0, 1, 0) * (real_t)p_height);
	for (Label3D *label : { target_label.get(), Object::cast_to<Label3D>(source_ual1->get_node_or_null(NodePath("Label"))),
				 Object::cast_to<Label3D>(source_ual2->get_node_or_null(NodePath("Label"))) }) {
		if (label != nullptr) {
			Vector3 at = label->get_position();
			at.y = (real_t)(2.15 - p_height);
			label->set_position(at);
		}
	}
}

void RawAnimationComparison::align_reference_facing(Node3D *p_source) {
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(p_source->find_child("Skeleton3D", true, false));
	Skeleton3D *target_skeleton = Object::cast_to<Skeleton3D>((Object *)target->get("skeleton"));
	ERR_FAIL_COND(skeleton == nullptr || target_skeleton == nullptr);
	const Vector3 target_facing = rest_body_facing(target_skeleton, "Hips", "Head", "LeftShoulder", "RightShoulder");
	const Vector3 source_facing = rest_body_facing(skeleton, "pelvis", "Head", "clavicle_l", "clavicle_r");
	if (target_facing.is_zero_approx() || source_facing.is_zero_approx()) {
		return;
	}
	p_source->rotate_y(source_facing.signed_angle_to(target_facing, Vector3(0, 1, 0)));
}

Vector3 RawAnimationComparison::rest_body_facing(Skeleton3D *p_skeleton, const StringName &p_hips, const StringName &p_head, const StringName &p_left, const StringName &p_right) {
	auto rest = [p_skeleton](const StringName &p_bone) { return p_skeleton->get_bone_global_rest(p_skeleton->find_bone(p_bone)).origin; };
	const Vector3 right = (rest(p_right) - rest(p_left)).normalized();
	const Vector3 up = (rest(p_head) - rest(p_hips)).normalized();
	Vector3 facing = right.cross(up);
	facing.y = 0.0;
	return facing.length_squared() > (real_t)0.0001 ? facing.normalized() : Vector3();
}

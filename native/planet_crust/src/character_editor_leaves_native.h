#pragma once

// The self-contained parts of the character editor (were tools/character_editor/*.gd): the triangle maths of the held-object checker, the material fixes for
// imported characters, the animation package resource, one attachment slot and the raw reference shown beside the editable character.

#include "object_ref.h"

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/bone_attachment3d.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/label3d.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/resource.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/variant/typed_array.hpp>

namespace godot {

// Triangles are an Array of [a, b, c] world points.
class MeshPenetrationGeometry : public RefCounted {
	GDCLASS(MeshPenetrationGeometry, RefCounted)

protected:
	static void _bind_methods();

public:
	static AABB triangles_aabb(const Array &p_triangles);
	static Array unique_triangle_vertices(const Array &p_triangles);
	static bool point_inside_triangles(const Vector3 &p_point, const Array &p_triangles, double p_ray_length);
	static Variant triangle_intersection_point(const Array &p_a, const Array &p_b);
	static Variant raycast_mesh_surface(const Array &p_triangles, const Vector3 &p_origin, const Vector3 &p_direction, double p_max_distance);
	static void collect_mesh_triangles(Node *p_node, Array p_out, const AABB &p_filter, bool p_use_filter);
	static void append_mesh_triangles(const Ref<Mesh> &p_mesh, const Transform3D &p_xform, Array p_out, const AABB &p_filter, bool p_use_filter);
};

// Fixes applied to characters imported in the session: no transparency, and the normal / roughness textures the importer left unwired.
class CharacterImportMaterialFixups : public RefCounted {
	GDCLASS(CharacterImportMaterialFixups, RefCounted)

protected:
	static void _bind_methods();

public:
	static void disable_mesh_transparency(const TypedArray<MeshInstance3D> &p_meshes);
	static void fix_unwired_textures(const TypedArray<MeshInstance3D> &p_meshes, const String &p_model_path);
	static Ref<ImageTexture> linear_texture_from_image(const Ref<Image> &p_image);
	static void invert_image_values(const Ref<Image> &p_image);
	static String classify_texture_role(const Ref<Image> &p_image);
};

class CharacterAnimationPackage : public Resource {
	GDCLASS(CharacterAnimationPackage, Resource)

	String package_id, display_name;
	PackedStringArray source_paths;

protected:
	static void _bind_methods();

public:
	String get_package_id() const { return package_id; }
	void set_package_id(const String &p_value) { package_id = p_value; }
	String get_display_name() const { return display_name; }
	void set_display_name(const String &p_value) { display_name = p_value; }
	PackedStringArray get_source_paths() const { return source_paths; }
	void set_source_paths(PackedStringArray p_value) { source_paths = p_value; }
};

// One independently editable object attached to a character skeleton bone.
class CharacterEditorAttachmentSlot : public RefCounted {
	GDCLASS(CharacterEditorAttachmentSlot, RefCounted)

	String display_name = "Attachment";
	StringName role = "prop";
	String object_path;
	StringName bone_name = "RightHand";
	ObjectRef<BoneAttachment3D> attachment_node;
	ObjectRef<Node3D> object_node;
	bool visible = true;

protected:
	static void _bind_methods();

public:
	String get_display_name() const { return display_name; }
	void set_display_name(const String &p_value) { display_name = p_value; }
	StringName get_role() const { return role; }
	void set_role(const StringName &p_value) { role = p_value; }
	String get_object_path() const { return object_path; }
	void set_object_path(const String &p_value) { object_path = p_value; }
	StringName get_bone_name() const { return bone_name; }
	void set_bone_name(const StringName &p_value) { bone_name = p_value; }
	BoneAttachment3D *get_attachment_node() const { return attachment_node; }
	void set_attachment_node(BoneAttachment3D *p_value) { attachment_node = p_value; }
	Node3D *get_object_node() const { return object_node; }
	void set_object_node(Node3D *p_value) { object_node = p_value; }
	bool get_visible() const { return visible; }
	void set_visible(bool p_value) { visible = p_value; }

	Dictionary serialize() const;
};

// The raw UAL reference shown beside the editable MotusMan target.
class RawAnimationComparison : public RefCounted {
	GDCLASS(RawAnimationComparison, RefCounted)

	bool enabled = false, has_raw_reference = false;
	ObjectRef<Node3D> target; // PlayerBody
	ObjectRef<Label3D> target_label;
	ObjectRef<Node3D> source_ual1, source_ual2, source;
	ObjectRef<AnimationPlayer> source_player;
	double preview_height = 0.0;

	bool activate_raw_source(const StringName &p_pack);
	void hide_references();
	void set_preview_height(double p_height);
	void align_reference_facing(Node3D *p_source);
	static Vector3 rest_body_facing(Skeleton3D *p_skeleton, const StringName &p_hips, const StringName &p_head, const StringName &p_left, const StringName &p_right);

protected:
	static void _bind_methods();

public:
	bool get_enabled() const { return enabled; }
	void set_enabled_flag(bool p_value) { enabled = p_value; }
	bool get_has_raw_reference() const { return has_raw_reference; }
	void set_has_raw_reference(bool p_value) { has_raw_reference = p_value; }

	void setup(Node3D *p_target, Label3D *p_label, Node3D *p_ual1, Node3D *p_ual2);
	String set_enabled(bool p_value, const StringName &p_animation);
	String play_animation(const StringName &p_clip);
	void set_paused(bool p_paused);
	void seek(double p_time);
	Vector3 get_frame_target() const;
};

} // namespace godot

#pragma once

// Native ports of ui/outfit_fit/editor.gd, limb_aligner.gd, comparison.gd and free_camera.gd: the sparse rest-pose garment fitter of the Character Creator, the
// gross rest-frame alignment of rigid distal-limb garment parts that runs before contact fitting, the read-only copy of the imported meshes used to compare, and
// the orbit / free inspection camera.

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/check_button.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/typed_array.hpp>

namespace godot {

class OutfitFitLimbAligner : public RefCounted {
	GDCLASS(OutfitFitLimbAligner, RefCounted)

protected:
	static void _bind_methods();

public:
	static Dictionary apply(const Dictionary &p_mesh_states, Dictionary p_auto_offsets, MeshInstance3D *p_body, const String &p_filter_mesh = String(), int64_t p_filter_surface = -1, int64_t p_filter_component = -1);
};

// Imported meshes remain untouched: each preview gets a rebuilt ArrayMesh whose vertex positions include the saved body / outfit specific control-point offsets.
class OutfitFitEditor : public Node3D {
	GDCLASS(OutfitFitEditor, Node3D)

	ObjectID camera_id;
	ObjectID outfit_root_id;
	ObjectID body_mesh_id;
	String body_id;
	String outfit_id;
	bool visualize_clipping = false;
	Dictionary mesh_states;
	Array handles;
	Dictionary handle_by_key;
	Dictionary edits;
	Dictionary auto_surface_offsets;
	Dictionary dots;
	String selected_key;
	bool editing = false;
	bool show_control_points = true;
	Array body_triangles;
	Dictionary body_triangle_grid;
	double body_normal_sign = 1.0;
	Ref<ArrayMesh> body_source_mesh;
	Dictionary clipped_body_vertices;
	Dictionary debug_body_vertices;
	Dictionary occluded_body_triangles;
	int64_t load_generation = 0;
	int64_t clip_refresh_generation = 0;
	int64_t selected_component_index = -1;
	bool isolate_selected = false;
	bool body_visible_before_load = true;
	Ref<StandardMaterial3D> dot_material;
	Ref<StandardMaterial3D> selected_dot_material;

	Node3D *outfit_root() const { return Object::cast_to<Node3D>(ObjectDB::get_instance(outfit_root_id)); }
	MeshInstance3D *body_mesh() const { return Object::cast_to<MeshInstance3D>(ObjectDB::get_instance(body_mesh_id)); }
	Camera3D *camera() const { return Object::cast_to<Camera3D>(ObjectDB::get_instance(camera_id)); }
	MeshInstance3D *dot_of(const Variant &p_key) const;
	void advance_outfit_skeletons();
	void clear_auto_offsets();
	int64_t auto_adjust_surfaces(double p_clearance, const String &p_filter_mesh = String(), int64_t p_filter_surface = -1, int64_t p_filter_component = -1);
	void capture_meshes();
	void build_handles();
	void build_dots();
	void clear_dots();
	void update_dot_visibility();
	void refresh_dot_positions();
	void refresh_dot_styles();
	void select_handle(const String &p_key, bool p_preserve_component = false);
	Dictionary measure_handle(const Dictionary &p_handle);
	void emit_selected();
	void rebuild_all_meshes();
	void refresh_clipping();
	void schedule_clipping_refresh();
	void rebuild_mesh(const String &p_mesh_key, const Dictionary &p_clipping_colors = Dictionary());
	Dictionary detect_clipping_colors(const String &p_mesh_key, int64_t p_filter_surface = -1, int64_t p_filter_component = -1);
	void build_body_triangle_grid();
	void refresh_body_occlusion(bool p_force_compute = false);
	void load_profile();
	String profile_path() const;
	Dictionary isolation_selection() const;
	void apply_body_isolation_visibility();
	void emit_status(const String &p_message) { emit_signal("status_changed", p_message); }

protected:
	static void _bind_methods();

public:
	void setup(Camera3D *p_camera);
	void clear_outfit();
	void load_outfit(Node3D *p_root, MeshInstance3D *p_body, const String &p_body_id, const String &p_outfit_id, bool p_visualize_clipping);
	Node3D *create_original_outfit_preview();
	Ref<ArrayMesh> get_original_body_mesh() const { return body_source_mesh; }
	void set_editing(bool p_enabled);
	void set_control_points_visible(bool p_enabled);
	void set_isolate_selected(bool p_enabled);
	void set_clipping_visualization(bool p_enabled);
	bool has_outfit() const;
	bool pick(const Vector2 &p_screen);
	void set_selected_distance(double p_distance, double p_radius);
	void reset_selected_distance();
	void reset_all();
	int64_t auto_adjust(double p_clearance = 0.005);
	int64_t fit_selected_surface(double p_clearance = 0.005);
	bool save_profile();
	TypedArray<Dictionary> get_clothing_surfaces() const;
	TypedArray<Dictionary> get_surface_components(const String &p_mesh_key, int64_t p_surface) const;
	bool select_surface(const String &p_mesh_key, int64_t p_surface, int64_t p_component = -1);
	void clear_surface_selection();
	Dictionary get_selected_surface() const;
	Vector3 get_selected_surface_center() const;
	bool get_isolate_selected() const { return isolate_selected; }
	void set_isolate_selected_raw(bool p_value) { isolate_selected = p_value; }

	// (deferred steps and the callables the solver is given)
	void initialize_clipping(int64_t p_generation);
	void refresh_clipping_after_delay(int64_t p_generation);
	void rebuild_geometry_only();
	PackedVector3Array deform_vertices(const String &p_mesh_key, int64_t p_surface, const PackedVector3Array &p_base);
	Dictionary closest_body_projection(const Vector3 &p_point, const String &p_region = String());
};

// Owns the read-only imported-mesh copy used for original / result inspection.
class OutfitFitComparison : public RefCounted {
	GDCLASS(OutfitFitComparison, RefCounted)

	bool enabled = false;
	Node3D *root = nullptr;
	Node *owner = nullptr;
	Label3D *fitted_label = nullptr;
	Label3D *original_label = nullptr;
	CheckButton *compare_button = nullptr;
	CheckButton *isolate_button = nullptr;
	CheckButton *debug_button = nullptr;
	CheckButton *control_points_button = nullptr;
	OutfitFitEditor *editor = nullptr;
	double spacing = 0.0;
	double distance_bonus = 0.0;
	double minimum_distance = 0.0;
	double maximum_distance = 0.0;
	bool debug_was_enabled = false;
	bool points_were_visible = false;
	ObjectID body_id;
	ObjectID outfit_id;

	void set_clean_inspection(bool p_value);

protected:
	static void _bind_methods();

public:
	void setup(Node *p_owner, OutfitFitEditor *p_editor, double p_spacing, double p_distance_bonus, double p_minimum_distance, double p_maximum_distance);
	void toggle(bool p_value);
	void rebuild();
	void clear();
	void refresh_materials();
	bool get_enabled() const { return enabled; }
	void set_enabled(bool p_value) { enabled = p_value; }
};

// The Character Creator's orbit camera and the optional captured-mouse inspection mode.
class OutfitFitFreeCamera : public RefCounted {
	GDCLASS(OutfitFitFreeCamera, RefCounted)

	bool enabled = false;
	Node3D *owner = nullptr;
	Camera3D *camera = nullptr;
	OutfitFitEditor *editor = nullptr;
	CheckButton *button = nullptr;
	Callable comparison_enabled;
	double orbit_sensitivity = 0.0;
	double zoom_step = 0.0;
	double minimum_distance = 0.0;
	double maximum_distance = 0.0;
	Vector3 face_target;
	double face_distance = 0.0;
	Vector3 default_target;
	double default_distance = 0.0;
	double comparison_spacing = 0.0;
	double comparison_distance_bonus = 0.0;
	bool orbiting = false;
	double free_yaw = 0.0;
	double free_pitch = 0.0;

	bool handle_free_input(const Ref<InputEvent> &p_event);
	void set_orbit_distance(double p_value);
	double orbit_distance() const;
	void kill_camera_tween();
	void handled();

protected:
	static void _bind_methods();

public:
	void setup(Node3D *p_owner, Camera3D *p_camera, OutfitFitEditor *p_editor, const Callable &p_comparison_enabled, const Dictionary &p_config);
	void toggle(bool p_value);
	void release();
	void process(double p_delta);
	bool handle_input(const Ref<InputEvent> &p_event);
	void update_orbit_camera();
	void toggle_face_focus();
	bool get_enabled() const { return enabled; }
	void set_enabled(bool p_value) { enabled = p_value; }
};

} // namespace godot

#include "outfit_fit_editor_native.h"

#include "outfit_fit_math_native.h"
#include "outfit_fit_solver_native.h"
#include "outfit_fit_view_native.h"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_magnify_gesture.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/scene_tree_timer.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/skin.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/tween.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace godot;

namespace {

const char *PROFILE_DIR = "res://assets/outfit_fit_profiles";
const int PROFILE_SCHEMA = 1;
const double HANDLE_GRID_SPACING = 0.04;
const double DEFAULT_RADIUS = 0.08;
const double PICK_RADIUS_PX = 14.0;
const double DOT_RADIUS = 0.009;
const double SELECTED_DOT_RADIUS = 0.016;
const double BODY_GRID_CELL_SIZE = 0.08;
const double AUTO_SEARCH_RADIUS = 0.45;
const double AUTO_MAX_OFFSET = 0.35;
const double MINIMUM_DISTAL_WEIGHT_COVERAGE = 0.85;
const double POSITION_EPSILON = 0.00001;
const double ROTATION_EPSILON_RADIANS = 0.0001;
const double FREE_MOVE_SPEED = 2.0;
const double FAST_MOVE_MULTIPLIER = 3.0;
const double MAX_FREE_PITCH = 89.0 * 3.14159265358979323846 / 180.0;

String one_decimal(double p_value) {
	char buffer[48];
	snprintf(buffer, sizeof(buffer), "%.1f", p_value);
	return String(buffer);
}

String handle_key(const String &p_mesh_key, int64_t p_surface, int64_t p_vertex) {
	return p_mesh_key + String("::") + String::num_int64(p_surface) + String("::") + String::num_int64(p_vertex);
}

Dictionary default_edit() {
	Dictionary edit;
	edit["offset"] = Vector3();
	edit["radius"] = DEFAULT_RADIUS;
	return edit;
}

String bind_bone_name(const Ref<Skin> &p_skin, Skeleton3D *p_skeleton, int64_t p_bind) {
	if (p_bind < 0 || p_bind >= p_skin->get_bind_count()) {
		return String();
	}
	const int bone = p_skin->get_bind_bone((int)p_bind);
	if (bone >= 0 && bone < p_skeleton->get_bone_count()) {
		return p_skeleton->get_bone_name(bone);
	}
	return String(p_skin->get_bind_name((int)p_bind));
}

String distal_leg_side(const String &p_bone_name) {
	const String name = p_bone_name.to_lower();
	bool distal = false;
	for (const char *token : { "calf", "shin", "lowerleg", "foot", "ankle", "ball", "toe" }) {
		if (name.contains(token)) {
			distal = true;
			break;
		}
	}
	if (!distal) {
		return String();
	}
	if (name.ends_with("_l") || name.ends_with(".l")) {
		return "left";
	}
	if (name.ends_with("_r") || name.ends_with(".r")) {
		return "right";
	}
	return String();
}

// {} or {"offsets": vertex -> offset, "side", "maximum_rotation", "maximum_translation"}
Dictionary component_alignment(MeshInstance3D *p_mesh, Skeleton3D *p_outfit, Skeleton3D *p_body, const Dictionary &p_surface, const Dictionary &p_component) {
	const Array arrays = p_surface["arrays"];
	const PackedVector3Array vertices = p_surface["base_vertices"];
	const PackedInt32Array bones = arrays[Mesh::ARRAY_BONES];
	const PackedFloat32Array weights = arrays[Mesh::ARRAY_WEIGHTS];
	const Ref<Skin> skin = p_mesh->get_skin();
	if (skin.is_null() || bones.size() == 0 || weights.size() == 0 || vertices.size() == 0) {
		return Dictionary();
	}
	const int64_t influences = bones.size() / vertices.size();
	if (influences <= 0) {
		return Dictionary();
	}
	const PackedInt32Array own = p_component["vertex_indices"];
	double left = 0.0;
	double right = 0.0;
	double total = 0.0;
	for (int64_t i = 0; i < own.size(); i++) {
		for (int64_t influence = 0; influence < influences; influence++) {
			const int64_t at = (int64_t)own[i] * influences + influence;
			const double weight = weights[at];
			if (weight <= 0.0) {
				continue;
			}
			total += weight;
			const String side = distal_leg_side(bind_bone_name(skin, p_outfit, bones[at]));
			if (side == "left") {
				left += weight;
			} else if (side == "right") {
				right += weight;
			}
		}
	}
	if (total <= 0.0) {
		return Dictionary();
	}
	const bool is_left = left >= right;
	if ((is_left ? left : right) / total < MINIMUM_DISTAL_WEIGHT_COVERAGE) {
		return Dictionary();
	}
	Dictionary corrections;
	double maximum_rotation = 0.0;
	double maximum_translation = 0.0;
	for (int64_t i = 0; i < own.size(); i++) {
		for (int64_t influence = 0; influence < influences; influence++) {
			const int64_t at = (int64_t)own[i] * influences + influence;
			if (weights[at] <= 0.0f) {
				continue;
			}
			const int64_t bind = bones[at];
			if (corrections.has(bind)) {
				continue;
			}
			const String bone_name = bind_bone_name(skin, p_outfit, bind);
			if (bone_name.is_empty()) {
				continue;
			}
			const int outfit_bone = p_outfit->find_bone(bone_name);
			const int body_bone = p_body->find_bone(bone_name);
			if (outfit_bone < 0 || body_bone < 0) {
				continue;
			}
			const Transform3D source = p_outfit->get_global_transform() * p_outfit->get_bone_global_rest(outfit_bone);
			const Transform3D target = p_body->get_global_transform() * p_body->get_bone_global_rest(body_bone);
			const Transform3D correction = target * source.affine_inverse();
			corrections[bind] = correction;
			maximum_rotation = std::max(maximum_rotation, (double)correction.basis.get_rotation_quaternion().get_angle());
			maximum_translation = std::max(maximum_translation, (double)correction.origin.length());
		}
	}
	if (corrections.is_empty() || (maximum_rotation < ROTATION_EPSILON_RADIANS && maximum_translation < POSITION_EPSILON)) {
		return Dictionary();
	}
	Dictionary offsets;
	for (int64_t i = 0; i < own.size(); i++) {
		const int64_t vertex = own[i];
		const Vector3 source_world = p_mesh->to_global(vertices[vertex]);
		Vector3 aligned;
		double applied = 0.0;
		for (int64_t influence = 0; influence < influences; influence++) {
			const int64_t at = vertex * influences + influence;
			const double weight = weights[at];
			if (weight <= 0.0 || !corrections.has((int64_t)bones[at])) {
				continue;
			}
			const Transform3D correction = corrections[(int64_t)bones[at]];
			aligned += correction.xform(source_world) * (real_t)weight;
			applied += weight;
		}
		if (applied <= 0.0) {
			continue;
		}
		if (applied < 1.0) {
			aligned += source_world * (real_t)(1.0 - applied);
		}
		offsets[vertex] = p_mesh->to_local(aligned) - vertices[vertex];
	}
	Dictionary out;
	out["offsets"] = offsets;
	out["side"] = is_left ? "left" : "right";
	out["maximum_rotation"] = maximum_rotation;
	out["maximum_translation"] = maximum_translation;
	return out;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// OutfitFitLimbAligner

void OutfitFitLimbAligner::_bind_methods() {
	ClassDB::bind_static_method("OutfitFitLimbAligner", D_METHOD("apply", "mesh_states", "auto_offsets", "body_mesh", "filter_mesh", "filter_surface", "filter_component"), &OutfitFitLimbAligner::apply, DEFVAL(String()), DEFVAL(-1), DEFVAL(-1));
}

Dictionary OutfitFitLimbAligner::apply(const Dictionary &p_mesh_states, Dictionary p_auto_offsets, MeshInstance3D *p_body, const String &p_filter_mesh, int64_t p_filter_surface, int64_t p_filter_component) {
	Dictionary vertex_sets;
	int64_t adjusted_vertices = 0;
	int64_t adjusted_components = 0;
	double maximum_rotation = 0.0;
	double maximum_translation = 0.0;
	Skeleton3D *body_skeleton = Object::cast_to<Skeleton3D>(p_body->get_node_or_null(p_body->get_skeleton_path()));
	if (body_skeleton != nullptr) {
		const bool filtering = !p_filter_mesh.is_empty() && p_filter_surface >= 0;
		const Array keys = p_mesh_states.keys();
		for (int64_t k = 0; k < keys.size(); k++) {
			if (filtering && (String)keys[k] != p_filter_mesh) {
				continue;
			}
			const Array surfaces = ((Dictionary)p_mesh_states[keys[k]])["surfaces"];
			for (int64_t s = 0; s < surfaces.size(); s++) {
				if (filtering && s != p_filter_surface) {
					continue;
				}
				Dictionary surface = surfaces[s];
				surface["rigid_fit_components"] = Dictionary();
				surface["rigid_fit_component_sides"] = Dictionary();
				surface.erase("rigid_fit_baseline_offsets");
				surface.erase("rigid_fit_component_links");
			}
		}
		for (int64_t k = 0; k < keys.size(); k++) {
			const String mesh_key = keys[k];
			if (filtering && mesh_key != p_filter_mesh) {
				continue;
			}
			const Dictionary state = p_mesh_states[keys[k]];
			MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>((Object *)state["node"]);
			Skeleton3D *outfit_skeleton = Object::cast_to<Skeleton3D>(mesh->get_node_or_null(mesh->get_skeleton_path()));
			if (outfit_skeleton == nullptr) {
				continue;
			}
			const Array surfaces = state["surfaces"];
			Array mesh_offsets = p_auto_offsets[mesh_key];
			for (int64_t s = 0; s < surfaces.size(); s++) {
				if (filtering && s != p_filter_surface) {
					continue;
				}
				Dictionary surface = surfaces[s];
				if (!(bool)surface["is_clothing"]) {
					continue;
				}
				const Array components = surface["components"];
				const bool single = filtering && p_filter_component >= 0;
				const int64_t start = single ? p_filter_component : 0;
				const int64_t end = single ? p_filter_component + 1 : components.size();
				for (int64_t c = start; c < end; c++) {
					if (c < 0 || c >= components.size()) {
						continue;
					}
					const Dictionary alignment = component_alignment(mesh, outfit_skeleton, body_skeleton, surface, components[c]);
					if (alignment.is_empty()) {
						continue;
					}
					Dictionary rigid = surface["rigid_fit_components"];
					rigid[c] = true;
					Dictionary sides = surface["rigid_fit_component_sides"];
					sides[c] = String(alignment["side"]);
					PackedVector3Array offsets = mesh_offsets[s];
					const Dictionary component_offsets = alignment["offsets"];
					if (!vertex_sets.has(mesh_key)) {
						vertex_sets[mesh_key] = Dictionary();
					}
					Dictionary mesh_sets = vertex_sets[mesh_key];
					Dictionary aligned = mesh_sets.get(s, Dictionary());
					const Array vertices = component_offsets.keys();
					for (int64_t i = 0; i < vertices.size(); i++) {
						const int64_t vertex = vertices[i];
						offsets.set(vertex, component_offsets[vertices[i]]);
						aligned[vertex] = true;
						adjusted_vertices++;
					}
					mesh_sets[s] = aligned;
					mesh_offsets[s] = offsets;
					adjusted_components++;
					maximum_rotation = std::max(maximum_rotation, (double)alignment["maximum_rotation"]);
					maximum_translation = std::max(maximum_translation, (double)alignment["maximum_translation"]);
				}
				if (!((Dictionary)surface["rigid_fit_components"]).is_empty()) {
					surface["rigid_fit_baseline_offsets"] = ((PackedVector3Array)mesh_offsets[s]).duplicate();
				}
			}
			p_auto_offsets[mesh_key] = mesh_offsets;
		}
		if (adjusted_vertices > 0) {
			OutfitFitComponents::synchronize_auto_offset_constraints(p_mesh_states, p_auto_offsets, p_filter_mesh, p_filter_surface);
		}
	}
	Dictionary out;
	out["vertices"] = adjusted_vertices;
	out["components"] = adjusted_components;
	out["maximum_rotation"] = maximum_rotation;
	out["maximum_translation"] = maximum_translation;
	out["vertex_sets"] = vertex_sets;
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// OutfitFitEditor

void OutfitFitEditor::_bind_methods() {
	ADD_SIGNAL(MethodInfo("selection_changed", PropertyInfo(Variant::STRING, "label"), PropertyInfo(Variant::FLOAT, "distance"), PropertyInfo(Variant::FLOAT, "radius")));
	ADD_SIGNAL(MethodInfo("selection_cleared"));
	ADD_SIGNAL(MethodInfo("status_changed", PropertyInfo(Variant::STRING, "message")));
	ClassDB::bind_method(D_METHOD("setup", "camera"), &OutfitFitEditor::setup);
	ClassDB::bind_method(D_METHOD("clear_outfit"), &OutfitFitEditor::clear_outfit);
	ClassDB::bind_method(D_METHOD("load_outfit", "root", "body_mesh", "body_id", "outfit_id", "visualize_clipping"), &OutfitFitEditor::load_outfit);
	ClassDB::bind_method(D_METHOD("_create_original_outfit_preview"), &OutfitFitEditor::create_original_outfit_preview);
	ClassDB::bind_method(D_METHOD("_get_original_body_mesh"), &OutfitFitEditor::get_original_body_mesh);
	ClassDB::bind_method(D_METHOD("set_editing", "enabled"), &OutfitFitEditor::set_editing);
	ClassDB::bind_method(D_METHOD("set_control_points_visible", "enabled"), &OutfitFitEditor::set_control_points_visible);
	ClassDB::bind_method(D_METHOD("_set_isolate_selected", "enabled"), &OutfitFitEditor::set_isolate_selected);
	ClassDB::bind_method(D_METHOD("set_clipping_visualization", "enabled"), &OutfitFitEditor::set_clipping_visualization);
	ClassDB::bind_method(D_METHOD("has_outfit"), &OutfitFitEditor::has_outfit);
	ClassDB::bind_method(D_METHOD("pick", "screen_position"), &OutfitFitEditor::pick);
	ClassDB::bind_method(D_METHOD("set_selected_distance", "distance", "radius"), &OutfitFitEditor::set_selected_distance);
	ClassDB::bind_method(D_METHOD("reset_selected_distance"), &OutfitFitEditor::reset_selected_distance);
	ClassDB::bind_method(D_METHOD("reset_all"), &OutfitFitEditor::reset_all);
	ClassDB::bind_method(D_METHOD("auto_adjust", "clearance"), &OutfitFitEditor::auto_adjust, DEFVAL(0.005));
	ClassDB::bind_method(D_METHOD("fit_selected_surface", "clearance"), &OutfitFitEditor::fit_selected_surface, DEFVAL(0.005));
	ClassDB::bind_method(D_METHOD("save_profile"), &OutfitFitEditor::save_profile);
	ClassDB::bind_method(D_METHOD("get_clothing_surfaces"), &OutfitFitEditor::get_clothing_surfaces);
	ClassDB::bind_method(D_METHOD("get_surface_components", "mesh_key", "surface_index"), &OutfitFitEditor::get_surface_components);
	ClassDB::bind_method(D_METHOD("select_surface", "mesh_key", "surface_index", "component_index"), &OutfitFitEditor::select_surface, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("clear_surface_selection"), &OutfitFitEditor::clear_surface_selection);
	ClassDB::bind_method(D_METHOD("get_selected_surface"), &OutfitFitEditor::get_selected_surface);
	ClassDB::bind_method(D_METHOD("get_selected_surface_center"), &OutfitFitEditor::get_selected_surface_center);
	ClassDB::bind_method(D_METHOD("get_isolate_selected"), &OutfitFitEditor::get_isolate_selected);
	ClassDB::bind_method(D_METHOD("set_isolate_selected_raw", "value"), &OutfitFitEditor::set_isolate_selected_raw);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_isolate_selected", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), "set_isolate_selected_raw", "get_isolate_selected");
	ClassDB::bind_method(D_METHOD("_initialize_clipping", "generation"), &OutfitFitEditor::initialize_clipping);
	ClassDB::bind_method(D_METHOD("_refresh_clipping_after_delay", "generation"), &OutfitFitEditor::refresh_clipping_after_delay);
	ClassDB::bind_method(D_METHOD("_rebuild_geometry_only"), &OutfitFitEditor::rebuild_geometry_only);
	ClassDB::bind_method(D_METHOD("_deform_vertices", "mesh_key", "surface_index", "base_vertices"), &OutfitFitEditor::deform_vertices);
	ClassDB::bind_method(D_METHOD("_closest_body_projection", "point", "region"), &OutfitFitEditor::closest_body_projection, DEFVAL(String()));
}

MeshInstance3D *OutfitFitEditor::dot_of(const Variant &p_key) const {
	const Variant dot = dots.get(p_key, Variant());
	if (dot.get_type() != Variant::OBJECT) {
		return nullptr;
	}
	return Object::cast_to<MeshInstance3D>(ObjectDB::get_instance((uint64_t)dot.operator ObjectID()));
}

void OutfitFitEditor::setup(Camera3D *p_camera) {
	camera_id = p_camera != nullptr ? p_camera->get_instance_id() : ObjectID();
	dot_material = OutfitFitComponents::dot_material(Color(0.1f, 0.95f, 1.0f));
	selected_dot_material = OutfitFitComponents::dot_material(Color(1.0f, 0.55f, 0.05f));
}

void OutfitFitEditor::clear_outfit() {
	load_generation++;
	clip_refresh_generation++;
	MeshInstance3D *body = body_mesh();
	if (body != nullptr) {
		if (body_source_mesh.is_valid()) {
			body->set_mesh(body_source_mesh);
		}
		body->set_visible(body_visible_before_load);
	}
	outfit_root_id = ObjectID();
	body_mesh_id = ObjectID();
	body_source_mesh.unref();
	body_id = String();
	outfit_id = String();
	visualize_clipping = false;
	mesh_states.clear();
	handles.clear();
	handle_by_key.clear();
	edits.clear();
	auto_surface_offsets.clear();
	body_triangles = Array();
	body_triangle_grid = Dictionary();
	body_normal_sign = 1.0;
	clipped_body_vertices.clear();
	debug_body_vertices.clear();
	occluded_body_triangles = Dictionary();
	selected_key = String();
	selected_component_index = -1;
	isolate_selected = false;
	body_visible_before_load = true;
	clear_dots();
	emit_signal("selection_cleared");
}

void OutfitFitEditor::load_outfit(Node3D *p_root, MeshInstance3D *p_body, const String &p_body_id, const String &p_outfit_id, bool p_visualize_clipping) {
	clear_outfit();
	outfit_root_id = p_root->get_instance_id();
	body_mesh_id = p_body->get_instance_id();
	body_visible_before_load = p_body->is_visible();
	body_source_mesh = p_body->get_mesh();
	body_id = p_body_id;
	outfit_id = p_outfit_id;
	visualize_clipping = p_visualize_clipping;
	capture_meshes();
	build_handles();
	load_profile();
	OutfitFitComponents::synchronize_auto_offset_constraints(mesh_states, auto_surface_offsets);
	rebuild_all_meshes();
	build_dots();
	update_dot_visibility();
	get_tree()->connect("process_frame", Callable(this, "_initialize_clipping").bind(load_generation), CONNECT_ONE_SHOT);
}

Node3D *OutfitFitEditor::create_original_outfit_preview() {
	Node3D *root = outfit_root();
	if (root == nullptr || mesh_states.is_empty()) {
		return nullptr;
	}
	Node3D *duplicate = Object::cast_to<Node3D>(root->duplicate());
	if (duplicate == nullptr) {
		return nullptr;
	}
	const Array keys = mesh_states.keys();
	for (int64_t k = 0; k < keys.size(); k++) {
		MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(duplicate->get_node_or_null(NodePath((String)keys[k])));
		if (mesh == nullptr) {
			continue;
		}
		mesh->set_mesh(((Dictionary)mesh_states[keys[k]])["source"]);
	}
	return duplicate;
}

void OutfitFitEditor::set_editing(bool p_enabled) {
	editing = p_enabled;
	if (!p_enabled) {
		selected_key = String();
		emit_signal("selection_cleared");
	}
	update_dot_visibility();
	refresh_dot_styles();
}

void OutfitFitEditor::set_control_points_visible(bool p_enabled) {
	show_control_points = p_enabled;
	update_dot_visibility();
}

void OutfitFitEditor::set_isolate_selected(bool p_enabled) {
	const Dictionary selected = get_selected_surface();
	const bool next = p_enabled && !selected.is_empty() && (int64_t)selected.get("component_index", -1) >= 0;
	if (next == isolate_selected) {
		return;
	}
	isolate_selected = next;
	apply_body_isolation_visibility();
	rebuild_all_meshes();
}

void OutfitFitEditor::set_clipping_visualization(bool p_enabled) {
	if (p_enabled == visualize_clipping) {
		return;
	}
	clip_refresh_generation++;
	visualize_clipping = p_enabled;
	clipped_body_vertices.clear();
	debug_body_vertices.clear();
	if (!p_enabled) {
		refresh_body_occlusion();
		return;
	}
	if (body_triangles.is_empty()) {
		build_body_triangle_grid();
	}
	refresh_clipping();
}

bool OutfitFitEditor::has_outfit() const {
	return outfit_root() != nullptr && !handles.is_empty();
}

bool OutfitFitEditor::pick(const Vector2 &p_screen) {
	Camera3D *view = camera();
	if (!editing || view == nullptr) {
		return false;
	}
	String best_key;
	double best_distance = PICK_RADIUS_PX * PICK_RADIUS_PX;
	double best_depth = INFINITY;
	for (int64_t i = 0; i < handles.size(); i++) {
		const String key = ((Dictionary)handles[i])["key"];
		MeshInstance3D *dot = dot_of(key);
		if (dot == nullptr || view->is_position_behind(dot->get_global_position())) {
			continue;
		}
		const double distance = view->unproject_position(dot->get_global_position()).distance_squared_to(p_screen);
		const double depth = view->get_global_position().distance_squared_to(dot->get_global_position());
		if (distance < best_distance || (Math::is_equal_approx(distance, best_distance) && depth < best_depth)) {
			best_key = key;
			best_distance = distance;
			best_depth = depth;
		}
	}
	if (best_key.is_empty()) {
		return false;
	}
	select_handle(best_key);
	return true;
}

void OutfitFitEditor::set_selected_distance(double p_distance, double p_radius) {
	if (selected_key.is_empty()) {
		return;
	}
	const Dictionary handle = handle_by_key.get(selected_key, Dictionary());
	const Dictionary measurement = measure_handle(handle);
	if (measurement.is_empty()) {
		emit_status("Could not find the body surface below this point");
		return;
	}
	const Vector3 current = measurement["world_position"];
	const Vector3 normal = measurement["normal"];
	const Vector3 corrected = current + normal * (real_t)(p_distance - (double)measurement["distance"]);
	const Dictionary state = mesh_states[handle["mesh"]];
	MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>((Object *)state["node"]);
	const Vector3 correction = mesh->to_local(corrected) - mesh->to_local(current);
	const Dictionary previous = edits.get(selected_key, default_edit());
	Dictionary edit;
	edit["offset"] = ((Vector3)previous["offset"] + correction).limit_length((real_t)AUTO_MAX_OFFSET);
	edit["radius"] = std::max(p_radius, 0.001);
	edits[selected_key] = edit;
	rebuild_geometry_only();
	refresh_dot_positions();
	schedule_clipping_refresh();
	emit_selected();
	emit_status("Unsaved fit changes");
}

void OutfitFitEditor::reset_selected_distance() {
	if (selected_key.is_empty()) {
		return;
	}
	Dictionary previous = edits.get(selected_key, default_edit());
	if (Math::is_equal_approx((double)previous["radius"], DEFAULT_RADIUS)) {
		edits.erase(selected_key);
	} else {
		previous["offset"] = Vector3();
		edits[selected_key] = previous;
	}
	rebuild_geometry_only();
	refresh_dot_positions();
	schedule_clipping_refresh();
	emit_selected();
	emit_status("Selected point distance reset; save to persist");
}

void OutfitFitEditor::reset_all() {
	edits.clear();
	clear_auto_offsets();
	occluded_body_triangles = Dictionary();
	MeshInstance3D *body = body_mesh();
	if (body != nullptr && body_source_mesh.is_valid()) {
		body->set_mesh(body_source_mesh);
	}
	rebuild_geometry_only();
	refresh_dot_positions();
	schedule_clipping_refresh();
	if (!selected_key.is_empty()) {
		emit_selected();
	}
	emit_status("All points reset; save to persist");
}

void OutfitFitEditor::clear_auto_offsets() {
	const Array meshes = auto_surface_offsets.values();
	for (int64_t m = 0; m < meshes.size(); m++) {
		Array mesh_offsets = meshes[m];
		for (int64_t s = 0; s < mesh_offsets.size(); s++) {
			PackedVector3Array offsets = mesh_offsets[s];
			offsets.fill(Vector3());
			mesh_offsets[s] = offsets;
		}
	}
}

int64_t OutfitFitEditor::auto_adjust(double p_clearance) {
	return auto_adjust_surfaces(p_clearance);
}

void OutfitFitEditor::advance_outfit_skeletons() {
	Node3D *root = outfit_root();
	if (root == nullptr) {
		return;
	}
	const TypedArray<Node> skeletons = root->find_children("*", "Skeleton3D", true, false);
	for (int64_t i = 0; i < skeletons.size(); i++) {
		Object::cast_to<Skeleton3D>((Object *)skeletons[i])->advance(0.0);
	}
}

int64_t OutfitFitEditor::auto_adjust_surfaces(double p_clearance, const String &p_filter_mesh, int64_t p_filter_surface, int64_t p_filter_component) {
	MeshInstance3D *body = body_mesh();
	if (!has_outfit() || body == nullptr) {
		emit_status("No body/outfit pair is loaded");
		return 0;
	}
	const bool filtering = !p_filter_mesh.is_empty() && p_filter_surface >= 0;
	advance_outfit_skeletons();
	Skeleton3D *body_skeleton = Object::cast_to<Skeleton3D>(body->get_node_or_null(body->get_skeleton_path()));
	if (body_skeleton != nullptr) {
		body_skeleton->advance(0.0);
	}
	if (body_triangles.is_empty()) {
		build_body_triangle_grid();
	}
	if (body_triangles.is_empty()) {
		emit_status("Could not build the body surface for Auto Adjust");
		return 0;
	}
	if (filtering) {
		Array selected_offsets = auto_surface_offsets[p_filter_mesh];
		PackedVector3Array offsets = selected_offsets[p_filter_surface];
		if (p_filter_component < 0) {
			offsets.fill(Vector3());
		} else {
			const PackedInt32Array vertices = OutfitFitComponents::vertex_indices(mesh_states, p_filter_mesh, p_filter_surface, p_filter_component);
			for (int64_t i = 0; i < vertices.size(); i++) {
				offsets.set(vertices[i], Vector3());
			}
		}
		selected_offsets[p_filter_surface] = offsets;
	} else {
		edits.clear();
		clear_auto_offsets();
	}
	const Dictionary limb = OutfitFitLimbAligner::apply(mesh_states, auto_surface_offsets, body, p_filter_mesh, p_filter_surface, p_filter_component);
	Dictionary context;
	context["mesh_states"] = mesh_states;
	context["auto_offsets"] = auto_surface_offsets;
	context["body_triangles"] = body_triangles;
	context["body_grid"] = body_triangle_grid;
	context["body_cell_size"] = BODY_GRID_CELL_SIZE;
	context["body_normal_sign"] = body_normal_sign;
	context["search_radius"] = AUTO_SEARCH_RADIUS;
	context["maximum_offset"] = AUTO_MAX_OFFSET;
	context["minimum_clearance_vertices"] = limb["vertex_sets"];
	context["rebuild_geometry"] = Callable(this, "_rebuild_geometry_only");
	context["closest_body_projection"] = Callable(this, "_closest_body_projection");
	const Dictionary result = OutfitFitSolver::run(context, p_clearance, p_filter_mesh, p_filter_surface, p_filter_component);
	refresh_body_occlusion(true);
	refresh_dot_positions();
	schedule_clipping_refresh();
	if (!selected_key.is_empty()) {
		emit_selected();
	}
	String alignment;
	if ((int64_t)limb["vertices"] > 0) {
		alignment = String("Aligned ") + String::num_int64(limb["vertices"]) + String(" distal-limb vertices across ") + String::num_int64(limb["components"]) + String(" components (max ") +
				one_decimal((double)limb["maximum_translation"] * 1000.0) + String::utf8(" mm / ") + one_decimal(Math::rad_to_deg((double)limb["maximum_rotation"])) + String::utf8("\xc2\xb0). ");
	}
	emit_status(alignment + String(result["status"]));
	return result["adjusted"];
}

int64_t OutfitFitEditor::fit_selected_surface(double p_clearance) {
	if (!has_outfit() || body_mesh() == nullptr) {
		emit_status("No body/outfit pair is loaded");
		return 0;
	}
	if (selected_key.is_empty()) {
		emit_status("No surface selected");
		return 0;
	}
	const Dictionary handle = handle_by_key.get(selected_key, Dictionary());
	const String mesh_key = handle.get("mesh", "");
	const int64_t surface = handle.get("surface", -1);
	const int64_t component = selected_component_index;
	const Dictionary state = mesh_states.get(mesh_key, Dictionary());
	const Array surfaces = state.get("surfaces", Array());
	if (state.is_empty()) {
		return 0;
	}
	const bool is_cloth = surface >= 0 && surface < surfaces.size();
	if (!is_cloth || !(bool)((Dictionary)surfaces[surface])["is_clothing"]) {
		if (is_cloth) {
			emit_status("Selected surface is skin, not clothing");
		}
		return 0;
	}
	return auto_adjust_surfaces(p_clearance, mesh_key, surface, component);
}

bool OutfitFitEditor::save_profile() {
	if (body_id.is_empty() || outfit_id.is_empty()) {
		emit_status("No body/outfit pair is loaded");
		return false;
	}
	refresh_body_occlusion(true);
	TypedArray<Dictionary> saved;
	const Array keys = edits.keys();
	for (int64_t i = 0; i < keys.size(); i++) {
		const String key = keys[i];
		const Dictionary edit = edits[keys[i]];
		const Vector3 offset = edit["offset"];
		if (offset.is_zero_approx()) {
			continue;
		}
		const Dictionary handle = handle_by_key.get(key, Dictionary());
		if (handle.is_empty()) {
			continue;
		}
		const Dictionary state = mesh_states[handle["mesh"]];
		const Array surfaces = state["surfaces"];
		const Dictionary surface = surfaces[(int64_t)handle["surface"]];
		const PackedVector3Array vertices = surface["base_vertices"];
		const Vector3 anchor = vertices[(int64_t)handle["vertex"]];
		Dictionary record;
		record["mesh"] = handle["mesh"];
		record["surface"] = handle["surface"];
		record["vertex"] = handle["vertex"];
		record["vertex_count"] = handle["vertex_count"];
		Array anchor_values;
		anchor_values.append(anchor.x);
		anchor_values.append(anchor.y);
		anchor_values.append(anchor.z);
		record["anchor"] = anchor_values;
		Array offset_values;
		offset_values.append(offset.x);
		offset_values.append(offset.y);
		offset_values.append(offset.z);
		record["offset"] = offset_values;
		record["radius"] = edit["radius"];
		saved.append(record);
	}
	Dictionary document;
	document["schema"] = PROFILE_SCHEMA;
	document["body_id"] = body_id;
	document["outfit_id"] = outfit_id;
	document["handles"] = saved;
	document["auto_surfaces"] = OutfitFitProfileCodec::encode_auto_offsets(auto_surface_offsets, mesh_states);
	document["body_occlusion"] = OutfitFitBodyOcclusion::encode(occluded_body_triangles);
	const Error error = DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(PROFILE_DIR));
	if (error != OK) {
		emit_status(String("Could not create profile directory: error ") + String::num_int64(error));
		return false;
	}
	const Ref<FileAccess> file = FileAccess::open(profile_path(), FileAccess::WRITE);
	if (file.is_null()) {
		emit_status(String("Could not write profile: error ") + String::num_int64(FileAccess::get_open_error()));
		return false;
	}
	file->store_string(JSON::stringify(document, "\t") + String("\n"));
	emit_status(String("Saved ") + String::num_int64(saved.size()) + String(" edited points to ") + profile_path());
	return true;
}

void OutfitFitEditor::capture_meshes() {
	Node3D *root = outfit_root();
	const TypedArray<Node> found = root->find_children("*", "MeshInstance3D", true, false);
	for (int64_t i = 0; i < found.size(); i++) {
		MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>((Object *)found[i]);
		const Ref<ArrayMesh> source = mesh->get_mesh();
		if (source.is_null()) {
			continue;
		}
		const String mesh_key = String(root->get_path_to(mesh));
		TypedArray<Dictionary> surfaces;
		Array auto_offsets;
		for (int s = 0; s < source->get_surface_count(); s++) {
			const Array arrays = source->surface_get_arrays(s);
			PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
			const TypedArray<Dictionary> components = OutfitFitLayers::surface_components(arrays);
			PackedInt32Array vertex_components;
			vertex_components.resize(vertices.size());
			vertex_components.fill(-1);
			for (int64_t c = 0; c < components.size(); c++) {
				const PackedInt32Array own = ((Dictionary)components[c])["vertex_indices"];
				for (int64_t v = 0; v < own.size(); v++) {
					vertex_components.set(own[v], (int32_t)c);
				}
			}
			Variant source_colors = arrays[Mesh::ARRAY_COLOR];
			if (source_colors.get_type() == Variant::PACKED_COLOR_ARRAY) {
				source_colors = ((PackedColorArray)source_colors).duplicate();
			}
			const Ref<Material> material = source->surface_get_material(s);
			Dictionary surface;
			surface["arrays"] = arrays;
			surface["source_colors"] = source_colors;
			surface["base_vertices"] = vertices.duplicate();
			surface["vertices"] = vertices.duplicate();
			surface["blend_shapes"] = source->surface_get_blend_shape_arrays(s);
			surface["format"] = (int64_t)source->surface_get_format(s);
			surface["material"] = material;
			surface["name"] = source->surface_get_name(s);
			surface["primitive"] = (int64_t)source->surface_get_primitive_type(s);
			surface["is_clothing"] = OutfitFitComponents::is_clothing_surface(material);
			surface["components"] = components;
			surface["layer_components"] = OutfitFitLayers::surface_layer_components(arrays);
			surface["vertex_components"] = vertex_components;
			surfaces.append(surface);
			PackedVector3Array offsets;
			offsets.resize(vertices.size());
			offsets.fill(Vector3());
			auto_offsets.append(offsets);
		}
		Dictionary state;
		state["node"] = mesh;
		state["source"] = source;
		state["surfaces"] = surfaces;
		mesh_states[mesh_key] = state;
		auto_surface_offsets[mesh_key] = auto_offsets;
	}
}

void OutfitFitEditor::build_handles() {
	const TypedArray<Dictionary> sampled = OutfitFitGridSampler::sample(mesh_states, HANDLE_GRID_SPACING);
	for (int64_t i = 0; i < sampled.size(); i++) {
		const Dictionary candidate = sampled[i];
		const String key = handle_key(candidate["mesh"], candidate["surface"], candidate["vertex"]);
		Dictionary handle = candidate.duplicate();
		const Dictionary state = mesh_states[handle["mesh"]];
		const Array surfaces = state["surfaces"];
		const Dictionary surface = surfaces[(int64_t)handle["surface"]];
		const PackedInt32Array vertex_components = surface["vertex_components"];
		handle["component"] = vertex_components[(int64_t)handle["vertex"]];
		handle["key"] = key;
		handles.append(handle);
		handle_by_key[key] = handle;
	}
}

void OutfitFitEditor::build_dots() {
	clear_dots();
	for (int64_t i = 0; i < handles.size(); i++) {
		MeshInstance3D *dot = memnew(MeshInstance3D);
		Ref<SphereMesh> sphere;
		sphere.instantiate();
		sphere->set_radius(DOT_RADIUS);
		sphere->set_height(DOT_RADIUS * 2.0);
		sphere->set_radial_segments(8);
		sphere->set_rings(4);
		dot->set_mesh(sphere);
		dot->set_material_override(dot_material);
		dot->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		add_child(dot);
		dots[((Dictionary)handles[i])["key"]] = dot;
	}
	refresh_dot_positions();
	refresh_dot_styles();
}

void OutfitFitEditor::clear_dots() {
	const Array keys = dots.keys();
	for (int64_t i = 0; i < keys.size(); i++) {
		MeshInstance3D *dot = dot_of(keys[i]);
		if (dot != nullptr) {
			dot->queue_free();
		}
	}
	dots.clear();
}

void OutfitFitEditor::update_dot_visibility() {
	String filter_mesh;
	int64_t filter_surface = -1;
	if (!selected_key.is_empty()) {
		const Dictionary selected = handle_by_key.get(selected_key, Dictionary());
		filter_mesh = selected.get("mesh", "");
		filter_surface = selected.get("surface", -1);
	}
	const Array keys = dots.keys();
	for (int64_t i = 0; i < keys.size(); i++) {
		MeshInstance3D *dot = dot_of(keys[i]);
		if (dot == nullptr) {
			continue;
		}
		if (!editing || !show_control_points) {
			dot->set_visible(false);
			continue;
		}
		const Dictionary handle = handle_by_key.get(keys[i], Dictionary());
		dot->set_visible(filter_mesh.is_empty() ||
				((String)handle.get("mesh", "") == filter_mesh && (int64_t)handle.get("surface", -1) == filter_surface &&
						(selected_component_index < 0 || (int64_t)handle.get("component", -1) == selected_component_index)));
	}
}

void OutfitFitEditor::refresh_dot_positions() {
	for (int64_t i = 0; i < handles.size(); i++) {
		const Dictionary handle = handles[i];
		const Dictionary state = mesh_states.get(handle["mesh"], Dictionary());
		if (state.is_empty()) {
			continue;
		}
		const Array surfaces = state["surfaces"];
		const Dictionary surface = surfaces[(int64_t)handle["surface"]];
		const PackedVector3Array vertices = surface["vertices"];
		MeshInstance3D *dot = dot_of(handle["key"]);
		MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>((Object *)state["node"]);
		if (dot != nullptr && mesh != nullptr) {
			dot->set_global_position(mesh->to_global(vertices[(int64_t)handle["vertex"]]));
		}
	}
}

void OutfitFitEditor::refresh_dot_styles() {
	const Array keys = dots.keys();
	for (int64_t i = 0; i < keys.size(); i++) {
		MeshInstance3D *dot = dot_of(keys[i]);
		if (dot == nullptr) {
			continue;
		}
		const bool selected = (String)keys[i] == selected_key;
		dot->set_material_override(selected ? selected_dot_material : dot_material);
		const double radius = selected ? SELECTED_DOT_RADIUS : DOT_RADIUS;
		const Ref<SphereMesh> sphere = dot->get_mesh();
		sphere->set_radius(radius);
		sphere->set_height(radius * 2.0);
	}
}

void OutfitFitEditor::select_handle(const String &p_key, bool p_preserve_component) {
	const bool was_isolated = isolate_selected;
	if (!p_preserve_component || selected_component_index < 0) {
		selected_component_index = -1;
		isolate_selected = false;
	}
	selected_key = p_key;
	apply_body_isolation_visibility();
	if (isolate_selected || was_isolated) {
		rebuild_geometry_only();
	}
	refresh_dot_styles();
	update_dot_visibility();
	emit_selected();
	refresh_clipping();
}

Dictionary OutfitFitEditor::measure_handle(const Dictionary &p_handle) {
	if (p_handle.is_empty()) {
		return Dictionary();
	}
	if (body_triangles.is_empty()) {
		build_body_triangle_grid();
	}
	const Dictionary state = mesh_states.get(p_handle["mesh"], Dictionary());
	if (state.is_empty()) {
		return Dictionary();
	}
	const Array surfaces = state["surfaces"];
	const Dictionary surface = surfaces[(int64_t)p_handle["surface"]];
	const PackedVector3Array vertices = surface["vertices"];
	const int64_t vertex = p_handle["vertex"];
	if (vertex < 0 || vertex >= vertices.size()) {
		return Dictionary();
	}
	MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>((Object *)state["node"]);
	const Vector3 world = mesh->to_global(vertices[vertex]);
	const Dictionary projection = closest_body_projection(world);
	if (projection.is_empty()) {
		return Dictionary();
	}
	const Vector3 normal = projection["normal"];
	Dictionary out;
	out["world_position"] = world;
	out["normal"] = normal;
	out["distance"] = (double)(world - (Vector3)projection["position"]).dot(normal);
	return out;
}

void OutfitFitEditor::emit_selected() {
	const Dictionary handle = handle_by_key.get(selected_key, Dictionary());
	if (handle.is_empty()) {
		emit_signal("selection_cleared");
		return;
	}
	const Dictionary edit = edits.get(selected_key, default_edit());
	const Dictionary measurement = measure_handle(handle);
	if (measurement.is_empty()) {
		emit_signal("selection_cleared");
		return;
	}
	const String label = String(handle["mesh"]) + String::utf8(" \xc2\xb7 surface ") + String::num_int64(handle["surface"]) + String::utf8(" \xc2\xb7 point ") + String::num_int64(handle["vertex"]);
	emit_signal("selection_changed", label, measurement["distance"], edit["radius"]);
}

void OutfitFitEditor::rebuild_all_meshes() {
	rebuild_geometry_only();
	refresh_clipping();
}

void OutfitFitEditor::rebuild_geometry_only() {
	const bool saved = visualize_clipping;
	visualize_clipping = false;
	const Array keys = mesh_states.keys();
	for (int64_t k = 0; k < keys.size(); k++) {
		rebuild_mesh(keys[k]);
	}
	visualize_clipping = saved;
}

void OutfitFitEditor::refresh_clipping() {
	if (!visualize_clipping || body_triangles.is_empty()) {
		return;
	}
	clipped_body_vertices.clear();
	debug_body_vertices.clear();
	advance_outfit_skeletons();
	String filter_mesh;
	int64_t filter_surface = -1;
	int64_t filter_component = -1;
	if (!selected_key.is_empty()) {
		const Dictionary handle = handle_by_key.get(selected_key, Dictionary());
		filter_mesh = handle.get("mesh", "");
		filter_surface = handle.get("surface", -1);
		filter_component = selected_component_index;
	}
	rebuild_geometry_only();
	if (!filter_mesh.is_empty()) {
		const Dictionary colors = detect_clipping_colors(filter_mesh, filter_surface, filter_component);
		Dictionary filtered;
		filtered[filter_surface] = colors.get(filter_surface, PackedColorArray());
		rebuild_mesh(filter_mesh, filtered);
	} else {
		const Array keys = mesh_states.keys();
		for (int64_t k = 0; k < keys.size(); k++) {
			rebuild_mesh(keys[k], detect_clipping_colors(keys[k]));
		}
	}
	OutfitFitVisualization::apply_body_clipping_colors(body_mesh(), body_source_mesh, clipped_body_vertices, debug_body_vertices, !selected_key.is_empty());
}

void OutfitFitEditor::schedule_clipping_refresh() {
	clip_refresh_generation++;
	const Ref<SceneTreeTimer> timer = get_tree()->create_timer(0.18);
	timer->connect("timeout", Callable(this, "_refresh_clipping_after_delay").bind(clip_refresh_generation), CONNECT_ONE_SHOT);
}

void OutfitFitEditor::refresh_clipping_after_delay(int64_t p_generation) {
	if (p_generation != clip_refresh_generation || outfit_root() == nullptr) {
		return;
	}
	if (visualize_clipping) {
		refresh_clipping();
	} else {
		refresh_body_occlusion();
	}
}

void OutfitFitEditor::initialize_clipping(int64_t p_generation) {
	if (p_generation != load_generation || outfit_root() == nullptr) {
		return;
	}
	build_body_triangle_grid();
	if (visualize_clipping) {
		refresh_clipping();
	} else {
		refresh_body_occlusion();
	}
}

void OutfitFitEditor::rebuild_mesh(const String &p_mesh_key, const Dictionary &p_clipping_colors) {
	const Dictionary state = mesh_states[p_mesh_key];
	const Ref<Mesh> source = state["source"];
	const Array surfaces = state["surfaces"];
	const Dictionary result = OutfitFitComponents::rebuild_preview_mesh(source, surfaces, p_mesh_key, p_clipping_colors, visualize_clipping, isolation_selection(), Callable(this, "_deform_vertices"));
	MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>((Object *)state["node"]);
	mesh->set_mesh(result["mesh"]);
}

Dictionary OutfitFitEditor::detect_clipping_colors(const String &p_mesh_key, int64_t p_filter_surface, int64_t p_filter_component) {
	Dictionary result;
	const Dictionary state = mesh_states[p_mesh_key];
	MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>((Object *)state["node"]);
	const Array surfaces = state["surfaces"];
	for (int64_t s = 0; s < surfaces.size(); s++) {
		const Dictionary surface = surfaces[s];
		if (!(bool)surface["is_clothing"] || (p_filter_surface >= 0 && s != p_filter_surface)) {
			continue;
		}
		const Array arrays = surface["arrays"];
		const PackedVector3Array world = OutfitFitGeometry::skin_vertices_world(mesh, arrays);
		PackedInt32Array component_indices;
		if (p_filter_component >= 0) {
			const Array components = surface["components"];
			if (p_filter_component < components.size()) {
				component_indices = ((Dictionary)components[p_filter_component])["indices"];
			}
		}
		result[s] = OutfitFitVisualization::clipping_colors(world, arrays, component_indices, body_triangles, body_triangle_grid, BODY_GRID_CELL_SIZE, body_normal_sign, clipped_body_vertices, debug_body_vertices);
	}
	return result;
}

PackedVector3Array OutfitFitEditor::deform_vertices(const String &p_mesh_key, int64_t p_surface, const PackedVector3Array &p_base) {
	PackedVector3Array result = PackedVector3Array(p_base).duplicate();
	Vector3 *out = result.ptrw();
	const Array mesh_offsets = auto_surface_offsets.get(p_mesh_key, Array());
	if (p_surface < mesh_offsets.size()) {
		const PackedVector3Array auto_offsets = mesh_offsets[p_surface];
		if (auto_offsets.size() == result.size()) {
			for (int64_t v = 0; v < result.size(); v++) {
				out[v] += auto_offsets[v];
			}
		}
	}
	struct Edit {
		Vector3 position, offset;
		double radius;
		int64_t component;
	};
	std::vector<Edit> relevant;
	Dictionary direct;
	const Array keys = edits.keys();
	for (int64_t i = 0; i < keys.size(); i++) {
		const Dictionary handle = handle_by_key.get(keys[i], Dictionary());
		if ((String)handle.get("mesh", "") == p_mesh_key && (int64_t)handle.get("surface", -1) == p_surface) {
			const Dictionary edit = edits[keys[i]];
			const Vector3 offset = edit["offset"];
			if (!offset.is_zero_approx()) {
				const int64_t vertex = handle["vertex"];
				relevant.push_back({ p_base[vertex], offset, edit["radius"], handle.get("component", -1) });
				direct[vertex] = offset;
			}
		}
	}
	if (relevant.empty()) {
		return result;
	}
	const Array surfaces = ((Dictionary)mesh_states[p_mesh_key])["surfaces"];
	const PackedInt32Array vertex_components = ((Dictionary)surfaces[p_surface])["vertex_components"];
	for (int64_t v = 0; v < p_base.size(); v++) {
		if (direct.has(v)) {
			out[v] += (Vector3)direct[v];
			continue;
		}
		Vector3 weighted;
		double total = 0.0;
		for (const Edit &edit : relevant) {
			if (edit.component != vertex_components[v]) {
				continue;
			}
			const double distance = p_base[v].distance_to(edit.position);
			if (distance >= edit.radius) {
				continue;
			}
			const double unit = 1.0 - distance / edit.radius;
			const double weight = unit * unit * (3.0 - 2.0 * unit);
			weighted += edit.offset * (real_t)weight;
			total += weight;
		}
		if (total > 0.0) {
			out[v] += weighted / (real_t)std::max(1.0, total);
		}
	}
	return result;
}

void OutfitFitEditor::build_body_triangle_grid() {
	MeshInstance3D *body = body_mesh();
	if (!body_triangles.is_empty() || body == nullptr || body_source_mesh.is_null()) {
		return;
	}
	const Dictionary result = OutfitFitVisualization::build_body_triangle_grid(body, body_source_mesh, BODY_GRID_CELL_SIZE);
	body_triangles = result["triangles"];
	body_triangle_grid = result["grid"];
	body_normal_sign = result["normal_sign"];
}

Dictionary OutfitFitEditor::closest_body_projection(const Vector3 &p_point, const String &p_region) {
	return OutfitFitGeometry::closest_body_projection(p_point, body_triangles, body_triangle_grid, BODY_GRID_CELL_SIZE, AUTO_SEARCH_RADIUS, body_normal_sign, p_region);
}

void OutfitFitEditor::refresh_body_occlusion(bool p_force_compute) {
	if (body_triangles.is_empty()) {
		build_body_triangle_grid();
	}
	occluded_body_triangles = OutfitFitBodyOcclusion::refresh(body_mesh(), body_source_mesh, outfit_root(), mesh_states, body_triangles, body_triangle_grid, BODY_GRID_CELL_SIZE, body_normal_sign,
			visualize_clipping, p_force_compute, Callable(this, "_rebuild_geometry_only"), occluded_body_triangles);
}

void OutfitFitEditor::load_profile() {
	const String path = profile_path();
	if (!FileAccess::file_exists(path)) {
		emit_status("No saved fit for this body/outfit");
		return;
	}
	const Ref<FileAccess> file = FileAccess::open(path, FileAccess::READ);
	if (file.is_null()) {
		emit_status("Could not read saved fit");
		return;
	}
	const Variant parsed = JSON::parse_string(file->get_as_text());
	if (parsed.get_type() != Variant::DICTIONARY) {
		emit_status("Saved fit is invalid JSON");
		return;
	}
	const Dictionary document = parsed;
	const Variant schema = document.get("schema", Variant());
	const bool schema_matches = (schema.get_type() == Variant::FLOAT || schema.get_type() == Variant::INT) && (double)schema == PROFILE_SCHEMA;
	const Variant saved_body = document.get("body_id", Variant());
	const Variant saved_outfit = document.get("outfit_id", Variant());
	if (!schema_matches || saved_body.get_type() != Variant::STRING || (String)saved_body != body_id || saved_outfit.get_type() != Variant::STRING || (String)saved_outfit != outfit_id) {
		emit_status("Saved fit does not match this body/outfit");
		return;
	}
	int64_t loaded = 0;
	const int64_t loaded_auto = OutfitFitProfileCodec::decode_auto_offsets(document.get("auto_surfaces", Array()), mesh_states, auto_surface_offsets);
	occluded_body_triangles = OutfitFitBodyOcclusion::decode(document.get("body_occlusion", Array()), body_source_mesh.is_valid() ? body_source_mesh->get_surface_count() : 0);
	const Array records = document.get("handles", Array());
	for (int64_t r = 0; r < records.size(); r++) {
		const Dictionary record = records[r];
		const String mesh_key = record.get("mesh", "");
		const int64_t surface_index = record.get("surface", -1);
		const int64_t vertex_index = record.get("vertex", -1);
		const Dictionary state = mesh_states.get(mesh_key, Dictionary());
		if (state.is_empty()) {
			continue;
		}
		const Array surfaces = state["surfaces"];
		if (surface_index < 0 || surface_index >= surfaces.size()) {
			continue;
		}
		const Dictionary surface = surfaces[surface_index];
		const PackedVector3Array vertices = surface["base_vertices"];
		if ((double)record.get("vertex_count", -1) != (double)vertices.size() || vertex_index < 0 || vertex_index >= vertices.size()) {
			continue;
		}
		const Array anchor = record.get("anchor", Array());
		if (anchor.size() != 3) {
			continue;
		}
		const Vector3 saved_anchor((real_t)(double)anchor[0], (real_t)(double)anchor[1], (real_t)(double)anchor[2]);
		if (!saved_anchor.is_equal_approx(vertices[vertex_index])) {
			continue;
		}
		const String key = handle_key(mesh_key, surface_index, vertex_index);
		// Grid sampling can choose different representative vertices than an older profile: a saved anchor stays an extra control, so old fits keep loading exactly.
		if (!handle_by_key.has(key)) {
			Dictionary handle;
			handle["key"] = key;
			handle["mesh"] = mesh_key;
			handle["surface"] = surface_index;
			handle["vertex"] = vertex_index;
			handle["vertex_count"] = vertices.size();
			handle["component"] = ((PackedInt32Array)surface["vertex_components"])[vertex_index];
			handles.append(handle);
			handle_by_key[key] = handle;
		}
		const Array values = record.get("offset", Array());
		if (values.size() != 3) {
			continue;
		}
		Dictionary edit;
		edit["offset"] = Vector3((real_t)(double)values[0], (real_t)(double)values[1], (real_t)(double)values[2]);
		edit["radius"] = (double)record.get("radius", DEFAULT_RADIUS);
		edits[key] = edit;
		loaded++;
	}
	emit_status(String("Loaded ") + String::num_int64(loaded) + String(" manual points and ") + String::num_int64(loaded_auto) + String(" contact-fit vertices"));
}

String OutfitFitEditor::profile_path() const {
	return String(PROFILE_DIR) + String("/") + OutfitFitProfileCodec::safe_id(body_id) + String("__") + OutfitFitProfileCodec::safe_id(outfit_id) + String(".json");
}

TypedArray<Dictionary> OutfitFitEditor::get_clothing_surfaces() const {
	return OutfitFitComponents::clothing_surfaces(mesh_states);
}

TypedArray<Dictionary> OutfitFitEditor::get_surface_components(const String &p_mesh_key, int64_t p_surface) const {
	return OutfitFitComponents::surface_components(mesh_states, p_mesh_key, p_surface);
}

bool OutfitFitEditor::select_surface(const String &p_mesh_key, int64_t p_surface, int64_t p_component) {
	for (int64_t i = 0; i < handles.size(); i++) {
		const Dictionary handle = handles[i];
		if ((String)handle["mesh"] == p_mesh_key && (int64_t)handle["surface"] == p_surface && (p_component < 0 || (int64_t)handle.get("component", -1) == p_component)) {
			selected_component_index = p_component;
			select_handle(handle["key"], true);
			return true;
		}
	}
	return false;
}

void OutfitFitEditor::clear_surface_selection() {
	if (selected_key.is_empty()) {
		return;
	}
	selected_key = String();
	selected_component_index = -1;
	isolate_selected = false;
	apply_body_isolation_visibility();
	rebuild_geometry_only();
	refresh_dot_styles();
	update_dot_visibility();
	emit_signal("selection_cleared");
	refresh_clipping();
}

Dictionary OutfitFitEditor::get_selected_surface() const {
	if (selected_key.is_empty()) {
		return Dictionary();
	}
	const Dictionary handle = handle_by_key.get(selected_key, Dictionary());
	if (handle.is_empty()) {
		return Dictionary();
	}
	Dictionary out;
	out["mesh_key"] = handle["mesh"];
	out["surface_index"] = handle["surface"];
	out["component_index"] = selected_component_index;
	return out;
}

Vector3 OutfitFitEditor::get_selected_surface_center() const {
	if (selected_key.is_empty()) {
		return Vector3();
	}
	const Dictionary handle = handle_by_key.get(selected_key, Dictionary());
	if (handle.is_empty()) {
		return Vector3();
	}
	return OutfitFitComponents::center(mesh_states, handle["mesh"], handle["surface"], selected_component_index);
}

Dictionary OutfitFitEditor::isolation_selection() const {
	return isolate_selected ? get_selected_surface() : Dictionary();
}

void OutfitFitEditor::apply_body_isolation_visibility() {
	MeshInstance3D *body = body_mesh();
	if (body != nullptr) {
		body->set_visible(isolate_selected ? false : body_visible_before_load);
	}
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// OutfitFitComparison

void OutfitFitComparison::_bind_methods() {
	ClassDB::bind_method(D_METHOD("setup", "owner", "editor", "spacing", "distance_bonus", "minimum_distance", "maximum_distance"), &OutfitFitComparison::setup);
	ClassDB::bind_method(D_METHOD("toggle", "value"), &OutfitFitComparison::toggle);
	ClassDB::bind_method(D_METHOD("rebuild"), &OutfitFitComparison::rebuild);
	ClassDB::bind_method(D_METHOD("clear"), &OutfitFitComparison::clear);
	ClassDB::bind_method(D_METHOD("refresh_materials"), &OutfitFitComparison::refresh_materials);
	ClassDB::bind_method(D_METHOD("get_enabled"), &OutfitFitComparison::get_enabled);
	ClassDB::bind_method(D_METHOD("set_enabled", "value"), &OutfitFitComparison::set_enabled);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "get_enabled");
}

void OutfitFitComparison::setup(Node *p_owner, OutfitFitEditor *p_editor, double p_spacing, double p_distance_bonus, double p_minimum_distance, double p_maximum_distance) {
	owner = p_owner;
	root = Object::cast_to<Node3D>(owner->get_node_or_null(NodePath("ComparisonRoot")));
	fitted_label = Object::cast_to<Label3D>(owner->get_node_or_null(NodePath("PreviewRoot/FittedLabel")));
	original_label = Object::cast_to<Label3D>(owner->get_node_or_null(NodePath("ComparisonRoot/OriginalLabel")));
	compare_button = Object::cast_to<CheckButton>(owner->get_node_or_null(NodePath("UI/FitPanel/Margin/VBox/CompareOriginal")));
	isolate_button = Object::cast_to<CheckButton>(owner->get_node_or_null(NodePath("UI/FitPanel/Margin/VBox/IsolateSelected")));
	debug_button = Object::cast_to<CheckButton>(owner->get_node_or_null(NodePath("UI/Panel/Margin/VBox/OutfitRow/DebugColors")));
	control_points_button = Object::cast_to<CheckButton>(owner->get_node_or_null(NodePath("UI/FitPanel/Margin/VBox/ShowControlPoints")));
	editor = p_editor;
	spacing = p_spacing;
	distance_bonus = p_distance_bonus;
	minimum_distance = p_minimum_distance;
	maximum_distance = p_maximum_distance;
}

void OutfitFitComparison::toggle(bool p_value) {
	if (p_value && !editor->has_outfit()) {
		compare_button->set_pressed_no_signal(false);
		return;
	}
	if (p_value && editor->get_isolate_selected()) {
		isolate_button->set_pressed_no_signal(false);
		editor->set_isolate_selected(false);
	}
	if (enabled == p_value) {
		if (p_value) {
			rebuild();
		}
		return;
	}
	enabled = p_value;
	fitted_label->set_visible(p_value);
	original_label->set_visible(p_value);
	set_clean_inspection(p_value);
	Vector3 target = owner->get("_orbit_target");
	double distance = owner->get("_orbit_distance");
	if (p_value) {
		root->set_position(Vector3((real_t)-spacing, 0, 0));
		target.x -= (real_t)(spacing * 0.5);
		distance = std::min(distance + distance_bonus, maximum_distance);
		rebuild();
	} else {
		clear();
		target.x += (real_t)(spacing * 0.5);
		distance = std::max(distance - distance_bonus, minimum_distance);
	}
	owner->set("_orbit_target", target);
	owner->set("_orbit_distance", distance);
	owner->call("_sync_fit_isolation_control");
	owner->call("_update_orbit_camera");
}

void OutfitFitComparison::set_clean_inspection(bool p_value) {
	if (p_value) {
		debug_was_enabled = debug_button->is_pressed();
		points_were_visible = control_points_button->is_pressed();
		debug_button->set_pressed_no_signal(false);
		control_points_button->set_pressed_no_signal(false);
		owner->call("_on_outfit_debug_colors_toggled", false);
		editor->set_control_points_visible(false);
	} else {
		debug_button->set_pressed_no_signal(debug_was_enabled);
		control_points_button->set_pressed_no_signal(points_were_visible);
		owner->call("_on_outfit_debug_colors_toggled", debug_was_enabled);
		editor->set_control_points_visible(points_were_visible);
	}
	debug_button->set_disabled(p_value);
	control_points_button->set_disabled(p_value);
}

void OutfitFitComparison::rebuild() {
	if (!enabled) {
		return;
	}
	clear();
	const Variant preview = owner->get("_preview_body");
	Node3D *preview_body = preview.get_type() == Variant::OBJECT ? Object::cast_to<Node3D>(ObjectDB::get_instance((uint64_t)preview.operator ObjectID())) : nullptr;
	if (preview_body == nullptr || !editor->has_outfit()) {
		return;
	}
	const String body_mesh_name = owner->call("_comparison_body_mesh_name");
	Node3D *body = Object::cast_to<Node3D>(preview_body->duplicate());
	if (body != nullptr) {
		body_id = body->get_instance_id();
		root->add_child(body);
		MeshInstance3D *base = Object::cast_to<MeshInstance3D>(body->find_child(body_mesh_name, true, false));
		if (base != nullptr && editor->get_original_body_mesh().is_valid()) {
			base->set_mesh(editor->get_original_body_mesh());
			owner->call("_apply_body_debug_material", base);
		}
	}
	Node3D *outfit = editor->create_original_outfit_preview();
	if (outfit != nullptr) {
		outfit_id = outfit->get_instance_id();
		root->add_child(outfit);
		owner->call("_apply_outfit_materials", outfit);
	}
}

void OutfitFitComparison::clear() {
	for (ObjectID *id : { &outfit_id, &body_id }) {
		Node *node = Object::cast_to<Node>(ObjectDB::get_instance(*id));
		if (node != nullptr) {
			memdelete(node);
		}
		*id = ObjectID();
	}
}

void OutfitFitComparison::refresh_materials() {
	if (!enabled) {
		return;
	}
	const String body_mesh_name = owner->call("_comparison_body_mesh_name");
	Node3D *body = Object::cast_to<Node3D>(ObjectDB::get_instance(body_id));
	if (body != nullptr) {
		MeshInstance3D *base = Object::cast_to<MeshInstance3D>(body->find_child(body_mesh_name, true, false));
		if (base != nullptr) {
			owner->call("_apply_body_debug_material", base);
		}
	}
	Node3D *outfit = Object::cast_to<Node3D>(ObjectDB::get_instance(outfit_id));
	if (outfit != nullptr) {
		owner->call("_apply_outfit_materials", outfit);
	}
}

// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// OutfitFitFreeCamera

void OutfitFitFreeCamera::_bind_methods() {
	ClassDB::bind_method(D_METHOD("setup", "owner", "camera", "editor", "comparison_enabled", "config"), &OutfitFitFreeCamera::setup);
	ClassDB::bind_method(D_METHOD("toggle", "value"), &OutfitFitFreeCamera::toggle);
	ClassDB::bind_method(D_METHOD("release"), &OutfitFitFreeCamera::release);
	ClassDB::bind_method(D_METHOD("process", "delta"), &OutfitFitFreeCamera::process);
	ClassDB::bind_method(D_METHOD("handle_input", "event"), &OutfitFitFreeCamera::handle_input);
	ClassDB::bind_method(D_METHOD("update_orbit_camera"), &OutfitFitFreeCamera::update_orbit_camera);
	ClassDB::bind_method(D_METHOD("toggle_face_focus"), &OutfitFitFreeCamera::toggle_face_focus);
	ClassDB::bind_method(D_METHOD("get_enabled"), &OutfitFitFreeCamera::get_enabled);
	ClassDB::bind_method(D_METHOD("set_enabled", "value"), &OutfitFitFreeCamera::set_enabled);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "get_enabled");
}

void OutfitFitFreeCamera::setup(Node3D *p_owner, Camera3D *p_camera, OutfitFitEditor *p_editor, const Callable &p_comparison_enabled, const Dictionary &p_config) {
	owner = p_owner;
	camera = p_camera;
	editor = p_editor;
	button = Object::cast_to<CheckButton>(owner->get_node_or_null(NodePath("UI/FitPanel/Margin/VBox/FreeCamera")));
	comparison_enabled = p_comparison_enabled;
	orbit_sensitivity = p_config["orbit_sensitivity"];
	zoom_step = p_config["zoom_step"];
	minimum_distance = p_config["minimum_distance"];
	maximum_distance = p_config["maximum_distance"];
	face_target = p_config["face_target"];
	face_distance = p_config["face_distance"];
	default_target = p_config["default_target"];
	default_distance = p_config["default_distance"];
	comparison_spacing = p_config["comparison_spacing"];
	comparison_distance_bonus = p_config["comparison_distance_bonus"];
}

void OutfitFitFreeCamera::toggle(bool p_value) {
	if (enabled == p_value) {
		return;
	}
	enabled = p_value;
	orbiting = false;
	kill_camera_tween();
	if (p_value) {
		free_pitch = camera->get_global_rotation().x;
		free_yaw = camera->get_global_rotation().y;
		Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_CAPTURED);
	} else {
		Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_VISIBLE);
		update_orbit_camera();
	}
}

void OutfitFitFreeCamera::release() {
	if (!enabled) {
		return;
	}
	button->set_pressed_no_signal(false);
	toggle(false);
}

void OutfitFitFreeCamera::process(double p_delta) {
	if (!enabled) {
		return;
	}
	Input *input = Input::get_singleton();
	const Vector2 planar = input->get_vector("move_left", "move_right", "move_forward", "move_back");
	const Vector3 movement(planar.x, input->get_axis("free_camera_down", "free_camera_up"), planar.y);
	if (movement.is_zero_approx()) {
		return;
	}
	double speed = FREE_MOVE_SPEED;
	if (input->is_action_pressed("sprint")) {
		speed *= FAST_MOVE_MULTIPLIER;
	}
	const Basis basis = camera->get_global_basis();
	const Vector3 direction = basis.get_column(0) * movement.x + -basis.get_column(2) * -movement.z + Vector3(0, 1, 0) * movement.y;
	camera->set_global_position(camera->get_global_position() + direction.normalized() * (real_t)speed * (real_t)p_delta);
}

bool OutfitFitFreeCamera::handle_input(const Ref<InputEvent> &p_event) {
	if (enabled) {
		return handle_free_input(p_event);
	}
	const Ref<InputEventMouseButton> button_event = p_event;
	const Ref<InputEventMagnifyGesture> magnify = p_event;
	const Ref<InputEventMouseMotion> motion = p_event;
	if (button_event.is_valid()) {
		if (button_event->get_button_index() == MOUSE_BUTTON_LEFT) {
			if (button_event->is_pressed() && editor->pick(button_event->get_position())) {
				orbiting = false;
				handled();
			} else {
				orbiting = button_event->is_pressed();
			}
		} else if (button_event->is_pressed() && button_event->get_button_index() == MOUSE_BUTTON_WHEEL_UP) {
			set_orbit_distance(orbit_distance() - zoom_step);
			update_orbit_camera();
		} else if (button_event->is_pressed() && button_event->get_button_index() == MOUSE_BUTTON_WHEEL_DOWN) {
			set_orbit_distance(orbit_distance() + zoom_step);
			update_orbit_camera();
		}
	} else if (magnify.is_valid()) {
		set_orbit_distance(orbit_distance() / std::max((double)magnify->get_factor(), 0.01));
		update_orbit_camera();
		handled();
	} else if (motion.is_valid() && orbiting) {
		const double limit = Math::deg_to_rad(60.0);
		owner->set("_orbit_yaw", (double)owner->get("_orbit_yaw") - motion->get_relative().x * orbit_sensitivity);
		owner->set("_orbit_pitch", CLAMP((double)owner->get("_orbit_pitch") + motion->get_relative().y * orbit_sensitivity, -limit, limit));
		update_orbit_camera();
	} else if (p_event->is_action_pressed("debug_menu") && !p_event->is_echo()) {
		toggle_face_focus();
	}
	return false;
}

void OutfitFitFreeCamera::update_orbit_camera() {
	if (enabled) {
		return;
	}
	kill_camera_tween();
	const double pitch = owner->get("_orbit_pitch");
	const double yaw = owner->get("_orbit_yaw");
	const double horizontal = std::cos(pitch);
	const Vector3 direction((real_t)(std::sin(yaw) * horizontal), (real_t)std::sin(pitch), (real_t)(std::cos(yaw) * horizontal));
	const Vector3 target = owner->get("_orbit_target");
	camera->set_global_position(target + direction * (real_t)orbit_distance());
	camera->look_at(target);
}

void OutfitFitFreeCamera::toggle_face_focus() {
	const bool focused = !(bool)owner->get("_face_focused");
	owner->set("_face_focused", focused);
	Vector3 target = focused ? face_target : default_target;
	double distance = focused ? face_distance : default_distance;
	if ((bool)comparison_enabled.call()) {
		target.x -= (real_t)(comparison_spacing * 0.5);
		distance += comparison_distance_bonus;
	}
	owner->set("_orbit_target", target);
	owner->set("_orbit_distance", distance);
	update_orbit_camera();
}

bool OutfitFitFreeCamera::handle_free_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid()) {
		free_yaw -= motion->get_relative().x * orbit_sensitivity;
		free_pitch = CLAMP(free_pitch - motion->get_relative().y * orbit_sensitivity, -MAX_FREE_PITCH, MAX_FREE_PITCH);
		camera->set_global_rotation(Vector3((real_t)free_pitch, (real_t)free_yaw, 0.0f));
		handled();
		return true;
	}
	if (p_event->is_action_pressed("ui_cancel") && !p_event->is_echo()) {
		release();
		handled();
		return true;
	}
	const Ref<InputEventMouseButton> button_event = p_event;
	const Ref<InputEventMagnifyGesture> magnify = p_event;
	if (button_event.is_valid() || magnify.is_valid()) {
		handled();
		return true;
	}
	return false;
}

void OutfitFitFreeCamera::handled() {
	owner->get_viewport()->set_input_as_handled();
}

void OutfitFitFreeCamera::set_orbit_distance(double p_value) {
	owner->set("_orbit_distance", CLAMP(p_value, minimum_distance, maximum_distance));
}

double OutfitFitFreeCamera::orbit_distance() const {
	return owner->get("_orbit_distance");
}

void OutfitFitFreeCamera::kill_camera_tween() {
	// (a Tween is reference counted: the property's value keeps it alive)
	const Variant held = owner->get("_camera_tween");
	const Ref<Tween> tween = held;
	if (tween.is_valid()) {
		tween->kill();
	}
	owner->set("_camera_tween", Variant());
}

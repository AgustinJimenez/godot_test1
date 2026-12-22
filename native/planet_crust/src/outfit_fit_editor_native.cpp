#include "outfit_fit_editor_native_internal.h"

namespace {
const double PICK_RADIUS_PX = 14.0;
const double AUTO_MAX_OFFSET = 0.35;
const double MINIMUM_DISTAL_WEIGHT_COVERAGE = 0.85;
const double POSITION_EPSILON = 0.00001;
const double ROTATION_EPSILON_RADIANS = 0.0001;

String one_decimal(double p_value) {
	char buffer[48];
	snprintf(buffer, sizeof(buffer), "%.1f", p_value);
	return String(buffer);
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

#include "outfit_fit_editor_native_internal.h"

namespace {
const double HANDLE_GRID_SPACING = 0.04;
const double DOT_RADIUS = 0.009;
const double SELECTED_DOT_RADIUS = 0.016;

} // namespace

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

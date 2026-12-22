#include "outfit_fit_editor_native_internal.h"

namespace {
const double FREE_MOVE_SPEED = 2.0;
const double FAST_MOVE_MULTIPLIER = 3.0;
const double MAX_FREE_PITCH = 89.0 * 3.14159265358979323846 / 180.0;

} // namespace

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

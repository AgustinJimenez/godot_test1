// CharacterEditor: the command-line automation and the MCP live bridge (tools/character_editor_mcp), with the held-object penetration check.
#include "character_editor_native.h"

#include "humanoid_retargeter_native.h"
#include "player_body_native.h"

#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/engine_debugger.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/popup_menu.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <godot_cpp/templates/sort_array.hpp>

using namespace godot;

namespace {

const int MAX_REPORTED_INTERSECTIONS = 25;

Vector3 parse_vector3(const String &p_value, const Vector3 &p_fallback) {
	const PackedStringArray parts = p_value.split(",");
	if (parts.size() < 3) {
		return p_fallback;
	}
	return Vector3((real_t)parts[0].to_float(), (real_t)parts[1].to_float(), (real_t)parts[2].to_float());
}

Array euler_degrees(const Basis &p_basis) {
	const Vector3 euler = p_basis.get_euler();
	return Array::make(Math::rad_to_deg((double)euler.x), Math::rad_to_deg((double)euler.y), Math::rad_to_deg((double)euler.z));
}

Array point_values(const Vector3 &p_value) {
	return Array::make(p_value.x, p_value.y, p_value.z);
}

Vector3 vector_of(const Array &p_values) {
	return Vector3((real_t)(double)p_values[0], (real_t)(double)p_values[1], (real_t)(double)p_values[2]);
}

int view_of(const String &p_name, int p_fallback) {
	if (p_name == "full") {
		return 0;
	}
	if (p_name == "hand") {
		return 1;
	}
	return p_name == "isolated" ? 2 : p_fallback;
}

// bone name -> track index
Dictionary tracked_bones(const Ref<Animation> &p_animation) {
	Dictionary result;
	for (int t = 0; t < p_animation->get_track_count(); t++) {
		const NodePath path = p_animation->track_get_path(t);
		if (path.get_subname_count() > 0) {
			result[String(path.get_subname(0))] = t;
		}
	}
	return result;
}

struct Worst {
	double diff = 0.0;
	String bone;
};

struct WorstFirst {
	bool operator()(const Worst &a, const Worst &b) const { return a.diff > b.diff; }
};

Dictionary diff_animations(const Ref<Animation> &p_reference, const Ref<Animation> &p_new) {
	const Dictionary reference = tracked_bones(p_reference);
	const Dictionary made = tracked_bones(p_new);
	double max_rotation = 0.0, max_position = 0.0;
	int64_t mismatches = 0, compared = 0;
	Dictionary per_bone;
	const Array bones = reference.keys();
	for (int64_t b = 0; b < bones.size(); b++) {
		const String bone = bones[b];
		if (!made.has(bone)) {
			mismatches++;
			continue;
		}
		const int from = reference[bone], to = made[bone];
		const int keys = p_reference->track_get_key_count(from);
		if (keys != p_new->track_get_key_count(to)) {
			mismatches++;
			continue;
		}
		for (int k = 0; k < keys; k++) {
			compared++;
			if (p_reference->track_get_type(from) == Animation::TYPE_ROTATION_3D) {
				const Quaternion a = p_reference->track_get_key_value(from, k);
				const Quaternion c = p_new->track_get_key_value(to, k);
				const double diff = Variant(a).call("angle_to", c); // (godot-cpp's own gives NaN for equal rotations)
				max_rotation = MAX(max_rotation, diff);
				per_bone[bone] = MAX((double)per_bone.get(bone, 0.0), diff);
				if (diff > 0.001) {
					mismatches++;
				}
			} else {
				const Vector3 a = p_reference->track_get_key_value(from, k);
				const Vector3 c = p_new->track_get_key_value(to, k);
				const double diff = a.distance_to(c);
				max_position = MAX(max_position, diff);
				if (diff > 0.0001) {
					mismatches++;
				}
			}
		}
	}
	std::vector<Worst> worst;
	const Array names = per_bone.keys();
	for (int64_t i = 0; i < names.size(); i++) {
		worst.push_back({ (double)per_bone[names[i]], names[i] });
	}
	SortArray<Worst, WorstFirst> sorter;
	if (!worst.empty()) {
		sorter.sort(worst.data(), (int64_t)worst.size());
	}
	Dictionary summary;
	for (size_t i = 0; i < MIN((size_t)8, worst.size()); i++) {
		summary[worst[i].bone] = worst[i].diff;
	}
	Dictionary out;
	out["worst_bones_rot_diff_radians"] = summary;
	// ("parity_ok", not "ok": the bridge client takes a top-level ok:false as the call failing and drops the data)
	out["parity_ok"] = mismatches == 0;
	out["ref_bone_count"] = reference.size();
	out["new_bone_count"] = made.size();
	out["keys_compared"] = compared;
	out["max_rot_diff_radians"] = max_rotation;
	out["max_pos_diff_meters"] = max_position;
	out["mismatches"] = mismatches;
	return out;
}

} // namespace

// ---- command line -----------------------------------------------------------------------------------------------------------------------------------------------

Dictionary CharacterEditor::automation_options() {
	Dictionary options;
	const PackedStringArray arguments = OS::get_singleton()->get_cmdline_user_args();
	for (int i = 0; i < arguments.size(); i++) {
		if (arguments[i].contains("=")) {
			options[arguments[i].get_slice("=", 0)] = arguments[i].get_slice("=", 1);
		}
	}
	return options;
}

void CharacterEditor::run_automation_args() {
	const Dictionary options = automation_options();
	if (options.is_empty() || body.is_null()) {
		return;
	}
	if (options.has("pose")) {
		load_pose_from_path(options["pose"], true);
	}
	if (options.has("animation")) {
		const StringName name = String(options["animation"]);
		select_animation_in_ui(name);
		set_animation(name);
	}
	// held-object options mean nothing without a held object
	if (body->get_supports_held_object()) {
		if (options.has("attachment_index")) {
			select_attachment_slot(String(options["attachment_index"]).to_int());
		}
		if (options.has("object")) {
			load_object(options["object"], true);
		}
		if (options.has("attachment")) {
			set_attachment_bone(StringName(String(options["attachment"])), false);
			select_attachment_in_ui(attachment_bone);
		}
		if (Node3D *object = held_object) {
			const String position = options.get("object_position", options.get("flashlight_position", ""));
			if (!position.is_empty()) {
				object->set_position(parse_vector3(position, object->get_position()));
			}
			const String rotation = options.get("object_rotation", options.get("flashlight_rotation", ""));
			if (!rotation.is_empty()) {
				object->set_rotation_degrees(parse_vector3(rotation, object->get_rotation_degrees()));
			}
			if (options.has("object_scale")) {
				object->set_scale(Vector3(1, 1, 1) * (real_t)String(options["object_scale"]).to_float());
			}
		}
	}
	if (options.has("bones") && modifier.get() != nullptr) {
		const PackedStringArray overrides = String(options["bones"]).split(";");
		for (int i = 0; i < overrides.size(); i++) {
			const int separator = overrides[i].find(":");
			if (separator <= 0) {
				continue;
			}
			const StringName bone = overrides[i].left(separator);
			if (skeleton()->find_bone(bone) >= 0) {
				modifier->set_bone_rotation(bone, parse_vector3(overrides[i].substr(separator + 1), modifier->get_bone_rotation(bone)));
			}
		}
	}
	sync_bone_controls();
	if (body->get_supports_held_object() && held_object.get() != nullptr) {
		sync_object_controls();
	}
	refresh_skeleton();
	if (options.has("view")) {
		const int view = view_of(options["view"], 0);
		view_picker->select(view);
		on_view_selected(view);
	}
	if (String(options.get("comparison", "false")) == "true") {
		on_editor_mode_pressed(true);
	}
	if (options.has("panel_size")) {
		const PackedStringArray parts = String(options["panel_size"]).split(",");
		if (parts.size() >= 2) {
			panel_user_layout = true;
			panel->set_size(Vector2((real_t)parts[0].to_float(), (real_t)parts[1].to_float()));
			expanded_panel_size = panel->get_size();
			clamp_panel_to_viewport(logical_viewport_size());
			update_panel_dependent_layout();
			update_panel_resize_handle();
		}
	}
	if (String(options.get("panel_collapsed", "false")) == "true" && !panel_collapsed) {
		on_collapse_panel_pressed();
	}
	if (String(options.get("root_motion", "false")) == "true") {
		root_motion_toggle->set_pressed_no_signal(true);
		on_root_motion_toggled(true);
	}
	if (options.has("time")) {
		const double time = String(options["time"]).to_float();
		body->get_anim_player()->seek(time, true);
		comparison->seek(time);
		body->get_anim_player()->pause();
		comparison->set_paused(true);
		pause_toggle->set_pressed_no_signal(true);
		refresh_skeleton();
	}
	if (options.has("bone")) {
		const StringName bone = String(options["bone"]);
		if (skeleton()->find_bone(bone) >= 0) {
			select_bone(bone, true);
		}
	}
	if (options.has("pick") && String(options["pick"]).split(",").size() >= 2) {
		after_frames(2, callable_mp(this, &CharacterEditor::automation_pick).bind(options));
		return;
	}
	automation_after_pick(options);
}

void CharacterEditor::automation_pick(const Dictionary &p_options) {
	const PackedStringArray parts = String(p_options["pick"]).split(",");
	if (pick_bone_at(Vector2((real_t)parts[0].to_float(), (real_t)parts[1].to_float()))) {
		UtilityFunctions::print("CHARACTER_EDITOR_PICKED:", selected_bone);
	}
	automation_after_pick(p_options);
}

// A double click at p_position; true if the selection changed.
bool CharacterEditor::pick_bone_at(const Vector2 &p_position) {
	const StringName previous = selected_bone;
	Ref<InputEventMouseButton> event;
	event.instantiate();
	event->set_position(p_position);
	event->set_button_index(MOUSE_BUTTON_LEFT);
	event->set_pressed(true);
	event->set_double_click(true);
	_input(event);
	return selected_bone != previous;
}

void CharacterEditor::automation_after_pick(const Dictionary &p_options) {
	if (p_options.has("hand_openness") && !hand_helper_side.is_empty()) {
		const double openness = CLAMP(String(p_options["hand_openness"]).to_float(), -1.0, 1.0);
		if (HSlider *slider = hand_openness_slider) {
			slider->set_value_no_signal(openness);
		}
		on_hand_openness_changed(openness);
	}
	if (p_options.has("angle")) {
		const String angle = p_options["angle"];
		if (joint_focus_active) {
			set_camera_angle(angle);
		} else {
			if (angle == "right") {
				orbit_yaw = Math_PI * 0.5;
			} else if (angle == "left") {
				orbit_yaw = -Math_PI * 0.5;
			} else if (angle == "back") {
				orbit_yaw = Math_PI;
			} else if (angle == "top") {
				orbit_pitch = 1.2;
			} else if (angle == "bottom") {
				orbit_pitch = -1.2;
			} else {
				orbit_yaw = 0.0;
			}
			update_orbit_camera();
		}
	}
	int stage = STAGE_ANIMATION;
	const bool rig = String(p_options.get("stage", "")) == "rig";
	if (rig) {
		stage = STAGE_RIG;
	}
	if (p_options.has("pose")) {
		stage = STAGE_REVIEW;
	}
	if (p_options.has("object") || p_options.has("attachment_index") || p_options.has("attachment") || p_options.has("object_position") || p_options.has("object_rotation") ||
			p_options.has("object_scale")) {
		stage = STAGE_ATTACHMENTS;
	}
	if (p_options.has("bone") || p_options.has("bones") || p_options.has("hand_openness") || p_options.has("pick")) {
		stage = STAGE_POSE;
	}
	if (rig) {
		stage = STAGE_RIG;
	}
	set_stage(stage, true);
	if (p_options.has("capture")) {
		after_frames(3, callable_mp(this, &CharacterEditor::capture_pose_image)
								.bind(String(p_options["capture"]), String(p_options.get("capture_ui", "false")) == "true", callable_mp(this, &CharacterEditor::automation_captured)));
	} else if (p_options.has("dump_bones")) {
		after_frames(3, callable_mp(this, &CharacterEditor::automation_dump).bind(String(p_options["dump_bones"])));
	}
}

void CharacterEditor::automation_captured(int p_error) {
	if (p_error != OK) {
		UtilityFunctions::push_error(vformat("Pose capture failed: %s", UtilityFunctions::error_string(p_error)));
	}
	get_tree()->quit();
}

void CharacterEditor::automation_dump(const String &p_filter) {
	UtilityFunctions::print("POSE_DUMP:", JSON::stringify(build_bone_pose_dump(p_filter)));
	get_tree()->quit();
}

Dictionary CharacterEditor::build_bone_pose_dump(const String &p_filter) const {
	Dictionary poses;
	for (int bone = 0; bone < skeleton()->get_bone_count(); bone++) {
		const String name = skeleton()->get_bone_name(bone);
		if (!p_filter.is_empty() && !name.contains(p_filter)) {
			continue;
		}
		const Transform3D local = skeleton()->get_bone_pose(bone);
		const Transform3D global = skeleton()->get_bone_global_pose(bone);
		Dictionary entry;
		entry["parent"] = skeleton()->get_bone_parent(bone);
		entry["local_rotation_degrees"] = euler_degrees(local.basis);
		entry["global_rotation_degrees"] = euler_degrees(global.basis);
		entry["global_origin"] = point_values(global.origin);
		poses[name] = entry;
	}
	return poses;
}

bool CharacterEditor::set_camera_angle(const String &p_angle) {
	const double distance = focused_camera_offset.length();
	Vector3 direction(0, 0, 1);
	if (p_angle == "right") {
		direction = Vector3(1, 0, 0);
	} else if (p_angle == "left") {
		direction = Vector3(-1, 0, 0);
	} else if (p_angle == "top") {
		direction = Vector3(0.0, 0.85, 0.5).normalized();
	} else if (p_angle == "bottom") {
		direction = Vector3(0.0, -0.85, 0.5).normalized();
	} else if (p_angle == "back") {
		direction = Vector3(0, 0, -1);
	}
	focused_camera_offset = direction * (real_t)distance;
	update_focused_camera();
	return true;
}

// ---- the live bridge --------------------------------------------------------------------------------------------------------------------------------------------

void CharacterEditor::reply(const Dictionary &p_reply) {
	EngineDebugger::get_singleton()->send_message("mcp:command_result", Array::make(JSON::stringify(p_reply)));
}

void CharacterEditor::reply_ok(const Variant &p_result) {
	Dictionary out;
	out["ok"] = true;
	out["result"] = p_result;
	reply(out);
}

void CharacterEditor::reply_error(const String &p_error) {
	Dictionary out;
	out["ok"] = false;
	out["error"] = p_error;
	reply(out);
}

void CharacterEditor::reply_status() {
	reply_ok(status_label->get_text());
}

// (EngineDebugger strips the "mcp:" prefix for this side)
bool CharacterEditor::on_mcp_message(const String &p_message, const Array &p_data) {
	const bool needs_no_character = p_message == "set_character" || p_message == "capture_screenshot" || p_message == "import_asset_result" || p_message == "test_import_character";
	if (body.is_null() && !needs_no_character) {
		load_character("player");
	}
	auto text = [&p_data](int p_index) { return p_data.size() > p_index ? String(p_data[p_index]) : String(); };
	auto number = [&p_data](int p_index) { return p_data.size() > p_index ? (double)p_data[p_index] : 0.0; };
	if (p_message == "request_pose_dump") {
		EngineDebugger::get_singleton()->send_message("mcp:pose_dump", Array::make(JSON::stringify(build_bone_pose_dump(text(0)))));
	} else if (p_message == "set_bone_rotation") {
		mcp_set_bone_rotation(p_data);
	} else if (p_message == "set_object_transform") {
		mcp_set_object_transform(p_data);
	} else if (p_message == "capture_screenshot") {
		capture_pose_image(text(0), p_data.size() > 1 && (bool)p_data[1], callable_mp(this, &CharacterEditor::mcp_captured).bind(text(0)));
	} else if (p_message == "set_view") {
		const int view = view_of(text(0), -1);
		if (view < 0) {
			reply_error(vformat("Unknown view '%s' (expected full/hand/isolated)", text(0)));
		} else {
			view_picker->select(view);
			on_view_selected(view);
			reply_ok(vformat("View set to %s", text(0)));
		}
	} else if (p_message == "select_bone") {
		if (skeleton()->find_bone(text(0)) < 0) {
			reply_error(vformat("Unknown bone %s", text(0)));
		} else {
			select_bone(text(0), true);
			reply_ok(vformat("Selected bone %s", text(0)));
		}
	} else if (p_message == "set_camera_angle") {
		if (!joint_focus_active) {
			reply_error("No bone is focused - call select_bone first");
		} else {
			set_camera_angle(text(0));
			reply_ok(vformat("Camera angle set to %s", text(0)));
		}
	} else if (p_message == "load_pose") {
		if (load_pose_from_path(text(0), true)) {
			reply_ok(vformat("Pose loaded from %s", text(0)));
		} else {
			reply_error(vformat("Could not load pose from %s", text(0)));
		}
	} else if (p_message == "save_pose") {
		if (save_pose_to_path(text(0))) {
			reply_ok(vformat("Pose saved to %s", text(0)));
		} else {
			reply_error(vformat("Could not save pose to %s", text(0)));
		}
	} else if (p_message == "set_animation") {
		select_animation_in_ui(text(0));
		set_animation(text(0));
		reply_ok(vformat("Animation set to %s", text(0)));
	} else if (p_message == "set_hand_openness") {
		if (hand_helper_side.is_empty()) {
			reply_error("No hand is currently focused - select a hand-side bone first");
		} else {
			const double openness = CLAMP(number(0), -1.0, 1.0);
			if (HSlider *slider = hand_openness_slider) {
				slider->set_value_no_signal(openness);
			}
			on_hand_openness_changed(openness);
			reply_ok(vformat("Hand openness set to %s", openness));
		}
	} else if (p_message == "pick_bone") {
		mcp_pick_bone(number(0), number(1));
	} else if (p_message == "get_object_state") {
		mcp_object_state();
	} else if (p_message == "check_penetration") {
		const Dictionary report = build_penetration_report();
		if (report.has("error")) {
			reply_error(report["error"]);
		} else {
			reply_ok(report);
		}
	} else if (p_message == "set_mesh_visible") {
		const bool visible = p_data.size() > 0 && (bool)p_data[0];
		const TypedArray<MeshInstance3D> meshes = body->get_meshes();
		for (int64_t i = 0; i < meshes.size(); i++) {
			Object::cast_to<MeshInstance3D>((Object *)meshes[i])->set_visible(visible);
		}
		reply_ok(vformat("Mesh visibility set to %s", visible));
	} else if (p_message == "set_show_bones") {
		const bool enabled = p_data.size() > 0 && (bool)p_data[0];
		show_bones_toggle->set_pressed_no_signal(enabled);
		on_show_bones_toggled(enabled);
		reply_ok(vformat("Show bones set to %s", enabled));
	} else if (p_message == "set_character") {
		const String kind = text(0);
		if (kind != "player" && kind != "y_bot" && kind != "x_bot" && !custom_characters.has(kind)) {
			reply_error(vformat("Unknown character '%s' (expected player, y_bot, x_bot, or a session-imported kind)", kind));
		} else {
			load_character(kind);
			reply_ok(vformat("Loaded %s", body->get_display_name()));
		}
	} else if (p_message == "import_asset_result") {
		const Variant parsed = JSON::parse_string(p_data.size() > 0 ? text(0) : String("{}"));
		if (parsed.get_type() == Variant::DICTIONARY) {
			pending_import_result = parsed;
		} else {
			pending_import_result = Dictionary();
			pending_import_result["ok"] = false;
			pending_import_result["error"] = "Malformed import result";
		}
	} else if (p_message == "test_import_character") {
		import_mode = IMPORT_CHARACTER;
		import_file(text(0), callable_mp(this, &CharacterEditor::mcp_import_done).bind((int64_t)custom_characters.size()));
	} else if (p_message == "test_button_click") {
		// emits the node's real "pressed", so a missing connection shows up
		Node *node = get_node_or_null(NodePath(text(0)));
		if (node != nullptr) {
			node->emit_signal("pressed");
		}
		reply_status();
	} else if (p_message == "test_popup_item_click") {
		if (MenuButton *menu = Object::cast_to<MenuButton>(get_node_or_null(NodePath(text(0))))) {
			menu->get_popup()->emit_signal("id_pressed", (int64_t)number(1));
		}
		reply_status();
	} else if (p_message == "test_retarget_parity") {
		mcp_retarget_parity(text(0), text(1), text(2), text(3));
	} else if (p_message == "get_character_bounds") {
		mcp_character_bounds();
	} else if (p_message == "get_bone_screen_positions") {
		mcp_bone_screen_positions();
	} else if (p_message == "click_custom_rig") {
		mcp_click_custom_rig(number(0), number(1));
	} else if (p_message == "custom_rig_action") {
		mcp_custom_rig_action(text(0), text(1), text(2));
	} else {
		return false;
	}
	return true;
}

// The mesh bounds' corners on screen: click coordinates without needing a screenshot.
void CharacterEditor::mcp_character_bounds() {
	if (body.is_null() || body->get_meshes().is_empty()) {
		reply_error("No character loaded");
		return;
	}
	Vector2 low(INFINITY, INFINITY), high(-INFINITY, -INFINITY);
	const TypedArray<MeshInstance3D> meshes = body->get_meshes();
	for (int64_t m = 0; m < meshes.size(); m++) {
		MeshInstance3D *part = Object::cast_to<MeshInstance3D>((Object *)meshes[m]);
		const AABB box = part->get_aabb();
		const Transform3D xform = part->get_global_transform();
		for (int corner = 0; corner < 8; corner++) {
			const Vector3 local = box.position + box.size * Vector3((real_t)(corner & 1), (real_t)((corner >> 1) & 1), (real_t)((corner >> 2) & 1));
			const Vector2 screen = camera->unproject_position(xform.xform(local));
			low = low.min(screen);
			high = high.max(screen);
		}
	}
	Dictionary result;
	result["min"] = Array::make(low.x, low.y);
	result["max"] = Array::make(high.x, high.y);
	result["center"] = Array::make((low.x + high.x) / 2.0, (low.y + high.y) / 2.0);
	result["stage"] = current_stage;
	result["custom_rig_active"] = custom_rig_active;
	result["skeleton_bone_count"] = skeleton()->get_bone_count();
	result["mesh_count"] = meshes.size();
	reply_ok(result);
}

// The custom rig's list rows are made at run time, with no scene path to click.
void CharacterEditor::mcp_custom_rig_action(const String &p_action, const String &p_bone, const String &p_extra) {
	if (p_action == "delete") {
		on_custom_bone_delete(p_bone);
	} else if (p_action == "set_parent") {
		on_custom_bone_set_parent(p_bone);
	} else if (p_action == "rename") {
		on_custom_bone_renamed(p_extra, p_bone);
	} else if (p_action == "force_rig_stage") {
		set_stage(STAGE_RIG, true);
	} else if (p_action == "finish") {
		finish_custom_rig(callable_mp(this, &CharacterEditor::reply_status));
		return;
	} else {
		reply_error(vformat("Unknown custom_rig_action '%s'", p_action));
		return;
	}
	reply_status();
}

// Places directly, without pick_bone's two-frame wait, which hangs while the window gets no frames.
void CharacterEditor::mcp_click_custom_rig(double p_x, double p_y) {
	if (body.is_null() || !custom_rig_active) {
		reply_error("Build Custom Rig mode is not active");
		return;
	}
	const int before = skeleton()->get_bone_count();
	const StringName parent_before = custom_active_parent;
	custom_rig_click(Vector2((real_t)p_x, (real_t)p_y));
	const int after = skeleton()->get_bone_count();
	if (after > before) {
		reply_ok(vformat("Placed bone %d (parent: %s)", after, custom_active_parent));
	} else if (custom_active_parent != parent_before) {
		reply_ok(vformat("Selected %s as active parent", custom_active_parent));
	} else {
		reply_ok("No hit at that position (nothing changed)");
	}
}

void CharacterEditor::mcp_bone_screen_positions() {
	if (body.is_null()) {
		reply_error("No character loaded");
		return;
	}
	Dictionary positions;
	for (int bone = 0; bone < skeleton()->get_bone_count(); bone++) {
		const Vector2 screen = camera->unproject_position(skeleton()->get_global_transform().xform(skeleton()->get_bone_global_pose(bone).origin));
		positions[skeleton()->get_bone_name(bone)] = Array::make(screen.x, screen.y);
	}
	reply_ok(positions);
}

void CharacterEditor::mcp_import_done(int64_t p_before) {
	Dictionary out;
	out["ok"] = (int64_t)custom_characters.size() > p_before;
	out["result"] = status_label->get_text();
	reply(out);
}

// Bakes p_source_clip onto the loaded skeleton and diffs it against the clip the character already has under "moves".
void CharacterEditor::mcp_retarget_parity(const String &p_glb, const StringName &p_source_clip, const StringName &p_clip, const String &p_manifest) {
	AnimationPlayer *player = body->get_anim_player();
	Ref<Animation> reference;
	if (player->has_animation_library("moves") && player->get_animation_library("moves")->has_animation(p_clip)) {
		reference = player->get_animation_library("moves")->get_animation(p_clip);
	}
	if (reference.is_null()) {
		reply_error(vformat("gameplay_clip %s not found in the loaded character's moves library", p_clip));
		return;
	}
	Dictionary manifest;
	const Ref<FileAccess> file = FileAccess::open(p_manifest, FileAccess::READ);
	if (file.is_valid()) {
		manifest = JSON::parse_string(file->get_as_text());
	}
	const Dictionary humanoid_map = manifest.get("humanoid_map", Dictionary());
	const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(p_glb);
	if (scene.is_null()) {
		reply_error(vformat("%s is not a scene", p_glb));
		return;
	}
	Node *instance = scene->instantiate();
	Skeleton3D *source = Object::cast_to<Skeleton3D>(instance->find_child("Skeleton3D", true, false));
	AnimationPlayer *source_player = Object::cast_to<AnimationPlayer>(instance->find_child("AnimationPlayer", true, false));
	Ref<Animation> animation;
	if (source_player != nullptr) {
		const TypedArray<StringName> libraries = source_player->get_animation_library_list();
		for (int i = 0; i < libraries.size(); i++) {
			const Ref<AnimationLibrary> library = source_player->get_animation_library(libraries[i]);
			if (library->has_animation(p_source_clip)) {
				animation = library->get_animation(p_source_clip);
				break;
			}
		}
	}
	if (animation.is_null() || source == nullptr) {
		memdelete(instance);
		reply_error(vformat("%s not found in %s", p_source_clip, p_glb));
		return;
	}
	const Ref<HumanoidBoneMapConfig> config = HumanoidRetargeter::build_bone_map_config(PlayerBody::bone_map(), humanoid_map);
	const Ref<Animation> made = HumanoidRetargeter::retarget_clip(source, animation, skeleton(), config, false);
	memdelete(instance);
	Dictionary diff = diff_animations(reference, made);
	diff["bone_map_entries"] = config->get("bone_map").call("size");
	reply_ok(diff);
}

void CharacterEditor::mcp_object_state() {
	Node3D *object = held_object;
	if (object == nullptr) {
		Dictionary out;
		out["ok"] = false;
		out["error"] = "The current pose has no selected attachment";
		out["attachments"] = serialize_attachments();
		reply(out);
		return;
	}
	Dictionary result;
	result["selected_attachment_index"] = selected_slot_index;
	result["attachments"] = serialize_attachments();
	result["object_scene"] = current_object_path;
	result["attachment_bone"] = String(attachment_bone);
	result["position"] = point_values(object->get_position());
	result["rotation_degrees"] = point_values(object->get_rotation_degrees());
	result["scale"] = object->get_scale().x;
	result["world_position"] = point_values(object->get_global_position());
	reply_ok(result);
}

// Mesh against mesh on the real deformed surface: a capsule estimate missed penetration that was plain on screen (a glove bulges past its bones). No physics
// shape queries: unreliable in editor context (godot#87429).
Dictionary CharacterEditor::build_penetration_report() {
	Dictionary error;
	if (!body->get_supports_held_object()) {
		error["error"] = vformat("%s has no held-object system to check penetration against", body->get_display_name());
		return error;
	}
	Node3D *object = held_object;
	if (object == nullptr) {
		error["error"] = "No held object is loaded";
		return error;
	}
	const TypedArray<MeshInstance3D> meshes = body->get_meshes();
	if (meshes.is_empty()) {
		error["error"] = "Character body mesh not found";
		return error;
	}
	Array object_triangles;
	MeshPenetrationGeometry::collect_mesh_triangles(object, object_triangles, AABB(), false);
	if (object_triangles.is_empty()) {
		error["error"] = "Held object has no mesh geometry to measure";
		return error;
	}
	const AABB object_box = MeshPenetrationGeometry::triangles_aabb(object_triangles).grow(0.03);
	// every part, baked at the current pose
	Array body_triangles;
	for (int64_t m = 0; m < meshes.size(); m++) {
		MeshInstance3D *part = Object::cast_to<MeshInstance3D>((Object *)meshes[m]);
		const Ref<ArrayMesh> baked = part->bake_mesh_from_current_skeleton_pose();
		MeshPenetrationGeometry::append_mesh_triangles(baked, part->get_global_transform(), body_triangles, object_box, true);
	}
	Array crossings;
	for (int64_t b = 0; b < body_triangles.size(); b++) {
		const Array body_triangle = body_triangles[b];
		for (int64_t o = 0; o < object_triangles.size(); o++) {
			const Variant hit = MeshPenetrationGeometry::triangle_intersection_point(body_triangle, object_triangles[o]);
			if (hit.get_type() != Variant::NIL) {
				crossings.append(point_values(hit));
				break;
			}
		}
		if (crossings.size() >= MAX_REPORTED_INTERSECTIONS) {
			break;
		}
	}
	// crossing tests miss an object wholly inside the hand: count ray crossings from its vertices
	const Array vertices = MeshPenetrationGeometry::unique_triangle_vertices(object_triangles);
	Array contained;
	if (crossings.size() < MAX_REPORTED_INTERSECTIONS) {
		const double ray_length = object_box.size.length();
		for (int64_t v = 0; v < vertices.size(); v++) {
			const Vector3 vertex = vertices[v];
			if (MeshPenetrationGeometry::point_inside_triangles(vertex, body_triangles, ray_length)) {
				contained.append(point_values(vertex));
				if (crossings.size() + contained.size() >= MAX_REPORTED_INTERSECTIONS) {
					break;
				}
			}
		}
	}
	Dictionary report;
	report["any_penetrating"] = !crossings.is_empty() || !contained.is_empty();
	report["surface_crossing_count"] = crossings.size();
	report["surface_crossing_points"] = crossings;
	report["contained_vertex_count"] = contained.size();
	report["contained_vertex_points"] = contained;
	report["body_triangles_checked"] = body_triangles.size();
	report["object_triangles_checked"] = object_triangles.size();
	return report;
}

void CharacterEditor::mcp_pick_bone(double p_x, double p_y) {
	// (two frames for a prior UI action to settle)
	after_frames(2, callable_mp(this, &CharacterEditor::mcp_pick_now).bind(p_x, p_y));
}

void CharacterEditor::mcp_pick_now(double p_x, double p_y) {
	const bool picked = pick_bone_at(Vector2((real_t)p_x, (real_t)p_y));
	reply_ok(picked ? vformat("Picked bone %s", selected_bone) : String("No bone was picked at that position (selection unchanged)"));
}

void CharacterEditor::mcp_set_bone_rotation(const Array &p_data) {
	const StringName bone = p_data.size() > 0 ? String(p_data[0]) : String();
	if (p_data.size() < 4 || skeleton()->find_bone(bone) < 0 || modifier.get() == nullptr) {
		reply_error(vformat("Unknown bone %s", bone));
		return;
	}
	const Vector3 rotation((real_t)(double)p_data[1], (real_t)(double)p_data[2], (real_t)(double)p_data[3]);
	modifier->set_bone_rotation(bone, rotation); // additive on the current clip, as the sliders are
	refresh_skeleton();
	reply_ok(vformat("%s rotation set to %s", bone, rotation));
}

void CharacterEditor::mcp_set_object_transform(const Array &p_data) {
	const Variant parsed = JSON::parse_string(p_data.size() > 0 ? String(p_data[0]) : String());
	if (parsed.get_type() != Variant::DICTIONARY) {
		reply_error("Malformed set_object_transform payload");
		return;
	}
	const Dictionary payload = parsed;
	if (payload.get("attachment_index", Variant()).get_type() != Variant::NIL) {
		select_attachment_slot((int)(double)payload["attachment_index"]);
	}
	Node3D *object = held_object;
	if (object == nullptr) {
		reply_error("The current pose has no selected attachment");
		return;
	}
	if (payload.get("position", Variant()).get_type() != Variant::NIL) {
		object->set_position(vector_of(payload["position"]));
	}
	if (payload.get("rotation", Variant()).get_type() != Variant::NIL) {
		object->set_rotation_degrees(vector_of(payload["rotation"]));
	}
	if (payload.get("scale", Variant()).get_type() != Variant::NIL) {
		object->set_scale(Vector3(1, 1, 1) * (real_t)(double)payload["scale"]);
	}
	refresh_skeleton();
	reply_ok("Object transform updated");
}

void CharacterEditor::mcp_captured(int p_error, const String &p_path) {
	if (p_error != OK) {
		reply_error(vformat("Capture failed: %s", UtilityFunctions::error_string(p_error)));
	} else {
		reply_ok(vformat("Captured to %s", p_path));
	}
}

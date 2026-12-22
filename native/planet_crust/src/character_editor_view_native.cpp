// CharacterEditor: the camera, the playback bar and the bone gizmo.
#include "character_editor_native.h"

#include <godot_cpp/classes/base_material3d.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {

const Vector3 CHARACTER_SPAWN_POSITION(0, 0.1, 0);
const Vector3 ATTACHMENT_VIEW_DIRECTION(-0.48, 0.12, 0.55);
const double ATTACHMENT_VIEW_DISTANCE = 0.95;
const double CAMERA_MOVE_DRAG_THRESHOLD = 5.0;
const double ARROW_ORBIT_SPEED = 1.2;
const double ARROW_MOVE_SPEED = 0.9;
const double MIN_ORBIT_DISTANCE = 0.45;
const double MAX_ORBIT_DISTANCE = 5.0;
const double FRAME_STEP = 1.0 / 60.0;
const double BONE_RADIUS = 0.006;
const double JOINT_RADIUS = 0.015;
const double SELECTED_JOINT_RADIUS = 0.021;
const double ROTATION_RING_RADIUS = 0.085;
const double RING_PICK_TOLERANCE = 0.018;
const double CHARACTER_PICK_RADIUS_PIXELS = 72.0;
const int CAMERA_MODE_ORBIT = 0;
const int CAMERA_MODE_MOVE = 1;

String format_time(double p_seconds) {
	const int64_t whole = (int64_t)std::floor(MAX(p_seconds, 0.0));
	const int64_t hundredths = (int64_t)std::floor(Math::fposmod(p_seconds, 1.0) * 100.0);
	return vformat("%02d:%02d.%02d", whole / 60, whole % 60, hundredths);
}

double screen_segment_distance(const Vector2 &p_point, const Vector2 &p_start, const Vector2 &p_end) {
	const Vector2 segment = p_end - p_start;
	const double length_squared = segment.length_squared();
	if (length_squared <= 0.0001) {
		return p_point.distance_to(p_start);
	}
	const double amount = CLAMP((double)(p_point - p_start).dot(segment) / length_squared, 0.0, 1.0);
	return p_point.distance_to(p_start + segment * (real_t)amount);
}

} // namespace

// ---- camera -----------------------------------------------------------------------------------------------------------------------------------------------------

void CharacterEditor::on_view_selected(int p_index) {
	joint_focus_active = false;
	orbiting = false;
	orbiting_joint = false;
	// only held-object characters have these meshes: swapping for any other would wipe its mesh with null
	if (body.is_valid() && body->get_supports_isolated_attachment() && body->get_mesh() != nullptr) {
		body->get_mesh()->set_mesh(p_index == 2 && isolated_attachment_mesh.is_valid() ? Ref<Mesh>(isolated_attachment_mesh) : full_body_mesh);
	}
	if (body.is_null()) {
		return;
	}
	if (p_index == 0) {
		frame_full_body();
	} else {
		frame_attachment();
	}
}

void CharacterEditor::on_free_camera_toggled(bool p_enabled) {
	captured = false;
	orbiting = false;
	orbiting_joint = false;
	Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_VISIBLE);
	if (p_enabled) {
		status_label->set_text("");
	} else if (joint_focus_active) {
		frame_selected_joint();
	} else {
		focus_character_general();
	}
}

void CharacterEditor::on_root_motion_toggled(bool p_moving) {
	root_motion_moving = p_moving;
	if (body.is_valid()) {
		body->get_node3d()->set_position(CHARACTER_SPAWN_POSITION);
	}
}

void CharacterEditor::focus_character_general() {
	joint_focus_active = false;
	if (body.is_null()) {
		return;
	}
	if (view_picker->get_selected() == 0) {
		frame_full_body();
	} else {
		frame_attachment();
	}
}

void CharacterEditor::on_pause_toggled(bool p_paused) {
	if (current_animation == StringName()) {
		pause_toggle->set_pressed_no_signal(false);
		status_label->set_text("");
		return;
	}
	comparison->set_paused(p_paused);
	if (p_paused) {
		body->get_anim_player()->pause();
	} else {
		body->get_anim_player()->play();
	}
	status_label->set_text("");
}

// The orbit state from the camera's offset to the orbit target.
void CharacterEditor::store_orbit_angles(const Vector3 &p_offset) {
	orbit_yaw = std::atan2((double)p_offset.x, (double)p_offset.z);
	orbit_pitch = std::asin(CLAMP((double)p_offset.y / MAX(orbit_distance, 0.001), -1.0, 1.0));
}

void CharacterEditor::frame_full_body() {
	if (body.is_null()) {
		return;
	}
	if (comparison->get_enabled()) {
		camera->set_fov(50.0);
		camera->set_h_offset(-1.9);
		orbit_target = comparison->get_frame_target();
		camera->set_global_position(orbit_target + Vector3(0.35, 0.2, 4.6));
	} else {
		camera->set_fov(44.0);
		const AABB bounds = body->get_global_visual_bounds();
		orbit_target = bounds.get_center();
		const Vector3 half = bounds.size * (real_t)0.5;
		const Vector2 viewport_size = get_viewport()->get_visible_rect().size;
		const double panel_right = (double)(panel->get_position().x + panel->get_size().x) * ui_scale;
		const double visible_right = visible_right_edge(viewport_size.x);
		const double uncovered = MAX(visible_right - panel_right - 16.0 * ui_scale, (double)viewport_size.x * 0.25);
		const double aspect = MAX(uncovered / MAX((double)viewport_size.y, 1.0), 0.1);
		const double vertical = std::tan(Math::deg_to_rad((double)camera->get_fov() * 0.5));
		const double horizontal = vertical * aspect;
		double fit = MAX((double)half.y / MAX(vertical, 0.01), (double)half.x / MAX(horizontal, 0.01));
		fit = MAX((fit + (double)half.z) * 1.1, MIN_ORBIT_DISTANCE);
		camera->set_h_offset(0.0);
		camera->set_global_position(orbit_target + Vector3((real_t)(fit * 0.2), (real_t)(fit * 0.06), (real_t)fit));
	}
	camera->look_at(orbit_target);
	if (!comparison->get_enabled()) {
		frame_target_in_visible_area(orbit_target);
	}
	const Vector3 offset = camera->get_global_position() - orbit_target;
	orbit_distance = offset.length();
	store_orbit_angles(offset);
	pitch = camera->get_rotation().x;
	yaw = camera->get_rotation().y;
}

void CharacterEditor::position_inspection_floor() {
	if (body.is_null()) {
		return;
	}
	const AABB bounds = body->get_global_visual_bounds();
	const Vector3 center = bounds.get_center();
	inspection_floor->set_global_position(Vector3(center.x, (real_t)((double)bounds.position.y - 0.004), center.z));
}

// The arrow keys in the Orbit and Move modes (Free Camera has its own WASD movement).
void CharacterEditor::process_arrow_key_camera(double p_delta) {
	Input *input = Input::get_singleton();
	if (camera_mode == CAMERA_MODE_ORBIT) {
		const double yaw_input = input->get_axis("ui_left", "ui_right");
		const double pitch_input = input->get_axis("ui_down", "ui_up");
		if (yaw_input == 0.0 && pitch_input == 0.0) {
			return;
		}
		orbit_yaw += yaw_input * ARROW_ORBIT_SPEED * p_delta;
		orbit_pitch = CLAMP(orbit_pitch + pitch_input * ARROW_ORBIT_SPEED * p_delta, -Math::deg_to_rad(80.0), Math::deg_to_rad(80.0));
		if (joint_focus_active) {
			focused_camera_offset = orbit_direction() * (real_t)orbit_distance;
		} else {
			update_orbit_camera();
		}
	} else if (camera_mode == CAMERA_MODE_MOVE) {
		const Vector2 pan = input->get_vector("ui_left", "ui_right", "ui_down", "ui_up");
		if (pan == Vector2()) {
			return;
		}
		const double scale = MAX(orbit_distance, MIN_ORBIT_DISTANCE) * ARROW_MOVE_SPEED * p_delta;
		const Basis basis = camera->get_global_basis();
		const Vector3 offset = (basis.get_column(0) * pan.x + basis.get_column(1) * pan.y) * (real_t)scale;
		camera->set_global_position(camera->get_global_position() + offset);
		orbit_target += offset;
	}
}

void CharacterEditor::update_orbit_camera() {
	camera->set_global_position(orbit_target + orbit_direction() * (real_t)orbit_distance);
	camera->look_at(orbit_target);
}

// The toolbar's preset views: the same target and zoom from another angle. Yaw 0 is the startup angle ("front").
void CharacterEditor::snap_side_view(int p_index) {
	const double yaws[4] = { 0.0, 90.0, 180.0, -90.0 };
	orbit_yaw = Math::deg_to_rad(yaws[p_index]);
	orbit_pitch = 0.0;
	update_orbit_camera();
}

// (just short of the poles: look_at() is undefined at exactly +-90 degrees)
void CharacterEditor::snap_vertical_view(bool p_from_top) {
	orbit_pitch = Math::deg_to_rad(p_from_top ? 80.0 : -80.0);
	update_orbit_camera();
}

Vector3 CharacterEditor::orbit_direction() const {
	const double horizontal = std::cos(orbit_pitch);
	return Vector3((real_t)(std::sin(orbit_yaw) * horizontal), (real_t)std::sin(orbit_pitch), (real_t)(std::cos(orbit_yaw) * horizontal));
}

void CharacterEditor::begin_focused_joint_orbit() {
	orbiting = true;
	orbiting_joint = true;
	orbit_distance = focused_camera_offset.length();
	if (orbit_distance <= 0.001) {
		orbit_distance = MIN_ORBIT_DISTANCE;
	}
	const Vector3 direction = focused_camera_offset / (real_t)orbit_distance;
	orbit_yaw = std::atan2((double)direction.x, (double)direction.z);
	orbit_pitch = std::asin(CLAMP((double)direction.y, -1.0, 1.0));
	status_label->set_text("");
}

void CharacterEditor::apply_camera_zoom(double p_factor) {
	if (joint_focus_active) {
		const double distance = CLAMP((double)focused_camera_offset.length() * p_factor, MIN_ORBIT_DISTANCE * 0.5, MAX_ORBIT_DISTANCE);
		focused_camera_offset = focused_camera_offset.normalized() * (real_t)distance;
		orbit_distance = distance;
		update_focused_camera();
	} else {
		orbit_distance = CLAMP(orbit_distance * p_factor, MIN_ORBIT_DISTANCE, MAX_ORBIT_DISTANCE);
		update_orbit_camera();
	}
}

void CharacterEditor::frame_attachment() {
	if (body.is_null()) {
		return;
	}
	const int bone = skeleton()->find_bone(attachment_bone);
	if (bone < 0) {
		return;
	}
	const Vector3 at = skeleton()->to_global(skeleton()->get_bone_global_pose(bone).origin);
	camera->set_fov(38.0);
	camera->set_h_offset(0.0);
	camera->set_global_position(at + ATTACHMENT_VIEW_DIRECTION.normalized() * (real_t)ATTACHMENT_VIEW_DISTANCE);
	camera->look_at(at);
	frame_target_in_visible_area(at);
	orbit_target = at;
	const Vector3 offset = camera->get_global_position() - orbit_target;
	orbit_distance = offset.length();
	store_orbit_angles(offset);
	pitch = camera->get_rotation().x;
	yaw = camera->get_rotation().y;
}

// Camera3D centres its target in the whole window, which can put a close-up behind the panel: solve h_offset so it centres in the uncovered part.
void CharacterEditor::frame_target_in_visible_area(const Vector3 &p_target) {
	const double width = get_viewport()->get_visible_rect().size.x;
	const double panel_right = CLAMP((double)(panel->get_position().x + panel->get_size().x) * ui_scale, 0.0, width * 0.9);
	const double visible_right = visible_right_edge(width);
	const double desired = (panel_right + visible_right) * 0.5;
	const double centered = camera->unproject_position(p_target).x;
	const double sample = -0.25;
	camera->set_h_offset(sample);
	const double sampled = camera->unproject_position(p_target).x;
	const double per_offset = (sampled - centered) / sample;
	if (std::abs(per_offset) <= 0.001) {
		camera->set_h_offset(0.0);
		return;
	}
	camera->set_h_offset(CLAMP((desired - centered) / per_offset, -4.0, 4.0));
}

void CharacterEditor::frame_selected_joint() {
	if (body.is_null()) {
		return;
	}
	const int bone = skeleton()->find_bone(selected_bone);
	if (bone < 0) {
		return;
	}
	const Vector3 target = skeleton()->to_global(skeleton()->get_bone_global_pose(bone).origin);
	Vector3 direction = (camera->get_global_position() - target).normalized();
	if (direction.is_zero_approx()) {
		direction = Vector3(0, 0, -1);
	}
	const double distance = String(selected_bone).contains("Hand") ? 0.48 : 0.72;
	focused_camera_offset = direction * (real_t)distance;
	camera->set_fov(38.0);
	camera->set_h_offset(0.0);
	camera->set_global_position(target + focused_camera_offset);
	camera->look_at(target);
	frame_target_in_visible_area(target);
	pitch = camera->get_rotation().x;
	yaw = camera->get_rotation().y;
}

void CharacterEditor::update_focused_camera() {
	if (body.is_null()) {
		return;
	}
	const int bone = skeleton()->find_bone(selected_bone);
	if (bone < 0) {
		return;
	}
	const Vector3 target = skeleton()->to_global(skeleton()->get_bone_global_pose(bone).origin);
	camera->set_global_position(target + focused_camera_offset);
	camera->look_at(target);
}

void CharacterEditor::begin_camera_move(const Vector2 &p_position) {
	moving_camera = true;
	camera_move_press_position = p_position;
	camera_move_previous_position = p_position;
	camera_move_started = false;
}

void CharacterEditor::end_camera_move() {
	moving_camera = false;
	camera_move_started = false;
}

void CharacterEditor::move_camera_from_drag(const Vector2 &p_position) {
	if (!camera_move_started) {
		if (p_position.distance_to(camera_move_press_position) < CAMERA_MOVE_DRAG_THRESHOLD) {
			return;
		}
		camera_move_started = true;
		activate_camera_move();
	}
	const Vector2 relative = p_position - camera_move_previous_position;
	camera_move_previous_position = p_position;
	const double scale = MAX(orbit_distance, MIN_ORBIT_DISTANCE) * 0.0015;
	const Basis basis = camera->get_global_basis();
	const Vector3 offset = (basis.get_column(0) * -relative.x + basis.get_column(1) * relative.y) * (real_t)scale;
	camera->set_global_position(camera->get_global_position() + offset);
	orbit_target += offset;
}

void CharacterEditor::activate_camera_move() {
	joint_focus_active = false;
	orbiting = false;
	orbiting_joint = false;
	orbit_target = camera->get_global_position() - camera->get_global_basis().get_column(2) * (real_t)orbit_distance;
	store_orbit_angles(camera->get_global_position() - orbit_target);
	status_label->set_text("");
}

// ---- playback bar -----------------------------------------------------------------------------------------------------------------------------------------------

void CharacterEditor::setup_transport() {
	playback_button->connect("pressed", callable_mp(this, &CharacterEditor::on_playback_pressed));
	playback_slider->connect("drag_started", callable_mp(this, &CharacterEditor::on_timeline_drag_started));
	playback_slider->connect("drag_ended", callable_mp(this, &CharacterEditor::on_timeline_drag_ended));
	playback_slider->connect("value_changed", callable_mp(this, &CharacterEditor::on_timeline_changed));
	playback_slider->set_step(FRAME_STEP);
	playback_toolbar->hide();
}

void CharacterEditor::update_transport() {
	if (body.is_null() || current_animation == StringName()) {
		playback_toolbar->hide();
		return;
	}
	AnimationPlayer *player = body->get_anim_player();
	// (assigned, not current: a paused clip has no "current" one; with none at all the engine only complains)
	const double length = player->get_assigned_animation().is_empty() ? 0.0 : (double)player->get_current_animation_length();
	if (length <= 0.0) {
		playback_toolbar->hide();
		return;
	}
	playback_toolbar->show();
	playback_slider->set_max(length);
	if (!timeline_dragging) {
		playback_slider->set_value_no_signal(CLAMP((double)player->get_current_animation_position(), 0.0, length));
	}
	update_time_label(playback_slider->get_value(), length);
	update_playback_icon();
}

void CharacterEditor::refresh_transport() {
	timeline_dragging = false;
	resume_after_drag = false;
	update_transport();
}

void CharacterEditor::on_playback_pressed() {
	if (body.is_null() || current_animation == StringName()) {
		return;
	}
	const bool pause = !pause_toggle->is_pressed();
	if (!pause) {
		AnimationPlayer *player = body->get_anim_player();
		if ((double)player->get_current_animation_position() >= (double)player->get_current_animation_length() - FRAME_STEP) {
			seek_preview(0.0);
		}
	}
	pause_toggle->set_pressed_no_signal(pause);
	on_pause_toggled(pause);
	update_playback_icon();
}

void CharacterEditor::on_timeline_drag_started() {
	if (body.is_null() || current_animation == StringName()) {
		return;
	}
	timeline_dragging = true;
	resume_after_drag = !pause_toggle->is_pressed();
	if (resume_after_drag) {
		pause_toggle->set_pressed_no_signal(true);
		on_pause_toggled(true);
	}
}

void CharacterEditor::on_timeline_drag_ended(bool p_changed) {
	if (!timeline_dragging) {
		return;
	}
	timeline_dragging = false;
	if (resume_after_drag) {
		pause_toggle->set_pressed_no_signal(false);
		on_pause_toggled(false);
	}
	resume_after_drag = false;
	update_playback_icon();
}

void CharacterEditor::on_timeline_changed(double p_value) {
	if (!timeline_dragging) {
		return;
	}
	seek_preview(p_value);
	update_time_label(p_value, playback_slider->get_max());
}

void CharacterEditor::seek_preview(double p_time) {
	body->get_anim_player()->seek(p_time, true);
	comparison->seek(p_time);
	skeleton()->advance(0.0);
}

void CharacterEditor::update_playback_icon() {
	const bool paused = pause_toggle->is_pressed();
	playback_button->set_button_icon(paused ? play_icon : pause_icon);
	playback_button->set_tooltip_text(paused ? "Play animation" : "Pause animation");
}

void CharacterEditor::update_time_label(double p_position, double p_length) {
	playback_time_label->set_text(vformat("%s / %s", format_time(p_position), format_time(p_length)));
}

// ---- bone gizmo -------------------------------------------------------------------------------------------------------------------------------------------------

// One unit tall, so each instance scales to its bone's length: flared shoulders and a slim middle read as a bone, not a pipe.
Ref<ArrayMesh> CharacterEditor::make_bone_segment_mesh() const {
	const int segments = 12;
	const Vector2 profile[8] = { Vector2(-0.5, 0.55), Vector2(-0.46, 1.6), Vector2(-0.38, 2.1), Vector2(-0.2, 0.85), Vector2(0.2, 0.85), Vector2(0.38, 2.1), Vector2(0.46, 1.6),
		Vector2(0.5, 0.55) };
	PackedVector3Array vertices, normals;
	PackedInt32Array indices;
	for (const Vector2 &ring : profile) {
		for (int i = 0; i < segments; i++) {
			const double angle = Math_TAU * (double)i / (double)segments;
			const Vector3 radial((real_t)std::cos(angle), 0.0, (real_t)std::sin(angle));
			vertices.push_back(Vector3((real_t)((double)radial.x * BONE_RADIUS * (double)ring.y), ring.x, (real_t)((double)radial.z * BONE_RADIUS * (double)ring.y)));
			normals.push_back(radial);
		}
	}
	for (int ring = 0; ring < 7; ring++) {
		const int current = ring * segments, next = (ring + 1) * segments;
		for (int i = 0; i < segments; i++) {
			const int following = (i + 1) % segments;
			for (const int index : { current + i, next + i, current + following, current + following, next + i, next + following }) {
				indices.push_back(index);
			}
		}
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_INDEX] = indices;
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	return mesh;
}

Ref<StandardMaterial3D> CharacterEditor::make_debug_material(const Color &p_color) {
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_albedo(p_color);
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
	material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	return material;
}

MeshInstance3D *CharacterEditor::make_debug_mesh_instance(const Ref<Mesh> &p_mesh, const Ref<Material> &p_material) {
	MeshInstance3D *instance = memnew(MeshInstance3D);
	instance->set_mesh(p_mesh);
	instance->set_material_override(p_material);
	instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	return instance;
}

void CharacterEditor::setup_bone_debug_materials() {
	bone_section_materials.clear();
	joint_section_materials.clear();
	const std::pair<const char *, Color> colors[] = { { "root", Color(1.0, 0.47, 0.16, 0.82) }, { "hips", Color(1.0, 0.72, 0.12, 0.82) }, { "spine", Color(0.22, 0.78, 1.0, 0.78) },
		{ "head", Color(1.0, 0.78, 0.24, 0.82) }, { "arm", Color(0.2, 0.58, 1.0, 0.78) }, { "finger", Color(1.0, 0.5, 0.18, 0.82) }, { "leg", Color(0.63, 0.42, 1.0, 0.78) },
		{ "other", Color(0.12, 0.72, 0.95, 0.78) } };
	for (const auto &entry : colors) {
		const StringName section = entry.first;
		const Color color = entry.second;
		bone_section_materials[section] = make_debug_material(color);
		joint_section_materials[section] = make_debug_material(Color(color.r, color.g, color.b, 0.96));
	}
}

void CharacterEditor::on_bone_slider_changed(double p_value, const StringName &p_bone, int p_axis, Label *p_label) {
	ERR_FAIL_NULL(modifier.get());
	Vector3 rotation = modifier->get_bone_rotation(p_bone);
	rotation[p_axis] = (real_t)p_value;
	modifier->set_bone_rotation(p_bone, rotation);
	const char *axes[3] = { "X", "Y", "Z" };
	p_label->set_text(vformat("%s  %+.0f", axes[p_axis], p_value));
	refresh_skeleton();
	update_bone_gizmo();
}

void CharacterEditor::on_bone_row_gui_input(const Ref<InputEvent> &p_event, const StringName &p_bone) {
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_null() || button->get_button_index() != MOUSE_BUTTON_LEFT || !button->is_pressed()) {
		return;
	}
	if (!show_bones_toggle->is_pressed()) {
		show_bones_toggle->set_pressed_no_signal(true);
		on_show_bones_toggled(true);
	}
	select_bone(p_bone, true);
	status_label->set_text(vformat("%s selected; drag an X, Y, or Z ring", display_bone_name(p_bone)));
	get_viewport()->set_input_as_handled();
}

void CharacterEditor::select_bone(const StringName &p_bone, bool p_focus) {
	selected_bone = p_bone;
	on_bone_selected_for_rig(p_bone);
	expand_section_for_bone(p_bone);
	if (p_bone == StringName("RightHand") || p_bone == StringName("LeftHand")) {
		expand_finger_sections(String(p_bone).trim_suffix("Hand"));
	}
	update_selected_bone_ui();
	update_pose_helpers();
	update_bone_gizmo();
	if (p_focus) {
		joint_focus_active = true;
		if (!free_camera_toggle->is_pressed()) {
			frame_selected_joint();
		}
	}
	if (bone_rows.has(p_bone)) {
		bone_scroll->call_deferred("ensure_control_visible", bone_rows[p_bone].row);
	}
}

void CharacterEditor::set_bone_axis_from_gizmo(const StringName &p_bone, int p_axis, double p_value) {
	ERR_FAIL_NULL(modifier.get());
	Vector3 rotation = modifier->get_bone_rotation(p_bone);
	rotation[p_axis] = (real_t)Math::wrapf(p_value, -180.0, 180.0);
	modifier->set_bone_rotation(p_bone, rotation);
	if (bone_rows.has(p_bone)) {
		const BoneRow &row = bone_rows[p_bone];
		const char *axes[3] = { "X", "Y", "Z" };
		row.sliders[p_axis]->set_value_no_signal(rotation[p_axis]);
		row.labels[p_axis]->set_text(vformat("%s  %+.0f", axes[p_axis], (double)rotation[p_axis]));
	}
	refresh_skeleton();
	update_bone_gizmo();
}

void CharacterEditor::on_show_bones_toggled(bool p_enabled) {
	// (the gizmo is rebuilt per character: this can fire while there is none)
	if (bone_debug_root.get() == nullptr) {
		return;
	}
	bone_debug_root->set_visible(p_enabled);
	if (p_enabled) {
		update_bone_gizmo();
	}
}

void CharacterEditor::on_axis_ring_toggled(bool p_enabled, int p_axis) {
	if (drag_axis == p_axis && !axis_ring_toggles[p_axis]->is_pressed()) {
		drag_axis = -1;
	}
	update_bone_gizmo();
}

void CharacterEditor::rebuild_bone_gizmo() {
	Node3D *root = bone_debug_root;
	if (root == nullptr || body.is_null()) {
		return;
	}
	// a bone's pose is separate from its rest: a newly added or edited bone would otherwise draw where its pose last was
	skeleton()->reset_bone_poses();
	for (const KeyValue<int, MeshInstance3D *> &entry : joint_instances) {
		entry.value->queue_free();
	}
	for (const KeyValue<int, MeshInstance3D *> &entry : bone_segments) {
		entry.value->queue_free();
	}
	joint_instances.clear();
	bone_segments.clear();
	visible_bone_indices.clear();
	for (int bone = 0; bone < skeleton()->get_bone_count(); bone++) {
		visible_bone_indices.push_back(bone);
	}
	for (const int bone : visible_bone_indices) {
		const String name = skeleton()->get_bone_name(bone);
		const StringName group = bone_visual_group(name);
		const Ref<Material> joint_look = joint_section_materials.get(group, joint_material);
		MeshInstance3D *joint = make_debug_mesh_instance(joint_mesh, joint_look);
		joint->set_name(vformat("Joint_%s", name));
		joint_instances[bone] = joint;
		root->add_child(joint);
		const int parent = skeleton()->get_bone_parent(bone);
		if (parent >= 0 && parent < skeleton()->get_bone_count() && !is_technical_root(parent)) {
			const Ref<Material> segment_look = bone_section_materials.get(group, bone_segment_material);
			MeshInstance3D *segment = make_debug_mesh_instance(bone_segment_mesh, segment_look);
			segment->set_name(vformat("Bone_%s", name));
			bone_segments[bone] = segment;
			root->add_child(segment);
		}
	}
	update_bone_gizmo();
}

void CharacterEditor::update_bone_gizmo() {
	if (bone_debug_root.get() == nullptr || !show_bones_toggle->is_pressed() || body.is_null()) {
		return;
	}
	Skeleton3D *bones = skeleton();
	const int selected = bones->find_bone(selected_bone);
	for (const int bone : visible_bone_indices) {
		if (!joint_instances.has(bone) || bone >= bones->get_bone_count()) {
			return;
		}
		const Transform3D pose = bones->get_bone_global_pose(bone);
		const StringName name = bones->get_bone_name(bone);
		const StringName group = bone_visual_group(name);
		MeshInstance3D *joint = joint_instances[bone];
		joint->set_position(pose.origin);
		const bool is_selected = bone == selected;
		const Ref<Material> joint_look = is_selected ? Ref<Material>(selected_joint_material) : Ref<Material>(joint_section_materials.get(group, joint_material));
		joint->set_material_override(joint_look);
		const double radius_scale = is_selected ? SELECTED_JOINT_RADIUS / JOINT_RADIUS : 1.0;
		if (is_technical_root(bone)) {
			joint->set_scale(Vector3(2.4, 0.22, 2.4) * (real_t)radius_scale);
		} else {
			joint->set_scale(Vector3(1, 1, 1) * (real_t)radius_scale * (real_t)joint_visual_scale(name));
		}
		if (!bone_segments.has(bone)) {
			continue;
		}
		const Vector3 parent_position = bones->get_bone_global_pose(bones->get_bone_parent(bone)).origin;
		const Vector3 offset = pose.origin - parent_position;
		MeshInstance3D *segment = bone_segments[bone];
		const Ref<Material> segment_look = is_selected ? Ref<Material>(selected_bone_material) : Ref<Material>(bone_section_materials.get(group, bone_segment_material));
		segment->set_material_override(segment_look);
		segment->set_position(parent_position + offset * (real_t)0.5);
		if (offset.length_squared() > (real_t)0.000001) {
			const real_t width = (real_t)joint_visual_scale(name);
			segment->set_basis(Basis(Quaternion(Vector3(0, 1, 0), offset.normalized())).scaled_local(Vector3(width, offset.length(), width)));
		}
	}
	update_rotation_rings(selected);
}

StringName CharacterEditor::bone_visual_group(const StringName &p_bone) {
	const String name = String(p_bone).to_lower().replace("_", "");
	auto any = [&name](std::initializer_list<const char *> p_parts) {
		for (const char *part : p_parts) {
			if (name.contains(part)) {
				return true;
			}
		}
		return false;
	};
	if (any({ "thumb", "index", "middle", "ring", "pinky", "little" })) {
		return "finger";
	}
	if (name.ends_with("root")) {
		return "root";
	}
	if (any({ "hips", "pelvis" })) {
		return "hips";
	}
	if (any({ "neck", "head" })) {
		return "head";
	}
	if (any({ "spine", "chest" })) {
		return "spine";
	}
	if (any({ "upleg", "thigh", "leg", "calf", "foot", "toe" })) {
		return "leg";
	}
	if (any({ "shoulder", "arm", "forearm", "hand", "wrist" })) {
		return "arm";
	}
	return "other";
}

// A parentless "root" bone above the hips.
bool CharacterEditor::is_technical_root(int p_bone) const {
	Skeleton3D *bones = skeleton();
	if (p_bone < 0 || bones->get_bone_parent(p_bone) >= 0 || !bones->get_bone_name(p_bone).to_lower().ends_with("root")) {
		return false;
	}
	for (int child = 0; child < bones->get_bone_count(); child++) {
		if (bones->get_bone_parent(child) != p_bone) {
			continue;
		}
		const String name = bones->get_bone_name(child).to_lower();
		if (name.contains("hips") || name.contains("pelvis")) {
			return true;
		}
	}
	return false;
}

double CharacterEditor::joint_visual_scale(const StringName &p_bone) {
	if (bone_visual_group(p_bone) == StringName("finger")) {
		return 0.48;
	}
	return String(p_bone).to_lower().contains("toe") ? 0.62 : 1.0;
}

double CharacterEditor::rotation_ring_scale(const StringName &p_bone) {
	const String name = String(p_bone).to_lower().replace("_", "");
	const StringName group = bone_visual_group(p_bone);
	if (group == StringName("finger")) {
		return 0.28;
	}
	if (name.contains("hand") || name.contains("wrist") || name.contains("foot") || name.contains("toe")) {
		return 0.45;
	}
	if (group == StringName("root")) {
		return 0.8;
	}
	if (group == StringName("hips")) {
		return 0.7;
	}
	if (group == StringName("arm") || group == StringName("leg") || group == StringName("head")) {
		return 0.58;
	}
	return 0.68;
}

void CharacterEditor::update_rotation_rings(int p_selected) {
	if (rotation_rings.size() < 3) {
		return;
	}
	bool shown = false;
	for (const int bone : visible_bone_indices) {
		shown = shown || (p_selected >= 0 && bone == p_selected);
	}
	for (int axis = 0; axis < 3; axis++) {
		rotation_rings[axis]->set_visible(shown && axis_ring_toggles[axis]->is_pressed());
	}
	if (!shown) {
		return;
	}
	const Transform3D pose = skeleton()->get_bone_global_pose(p_selected);
	const Basis bone_basis = pose.basis.orthonormalized();
	const double ring_scale = rotation_ring_scale(skeleton()->get_bone_name(p_selected));
	const Basis axis_rotations[3] = { Basis::from_euler(Vector3(0.0, 0.0, (real_t)(-Math_PI * 0.5))), Basis(), Basis::from_euler(Vector3((real_t)(Math_PI * 0.5), 0.0, 0.0)) };
	for (int axis = 0; axis < 3; axis++) {
		rotation_rings[axis]->set_position(pose.origin);
		rotation_rings[axis]->set_basis(bone_basis * axis_rotations[axis]);
		rotation_rings[axis]->set_scale(Vector3(1, 1, 1) * (real_t)ring_scale);
	}
}

// ---- the held object's sliders ----------------------------------------------------------------------------------------------------------------------------------

void CharacterEditor::on_object_position_changed(double p_value, int p_axis) {
	Node3D *object = held_object;
	if (syncing_controls || object == nullptr) {
		return;
	}
	Vector3 position = object->get_position();
	position[p_axis] = (real_t)p_value;
	object->set_position(position);
	position_values[p_axis]->set_text(vformat("%+.3f", p_value));
	refresh_skeleton();
}

void CharacterEditor::on_object_rotation_changed(double p_value, int p_axis) {
	Node3D *object = held_object;
	if (syncing_controls || object == nullptr) {
		return;
	}
	Vector3 rotation = object->get_rotation_degrees();
	rotation[p_axis] = (real_t)p_value;
	object->set_rotation_degrees(rotation);
	rotation_values[p_axis]->set_text(vformat("%+.1f", p_value));
	refresh_skeleton();
}

void CharacterEditor::on_object_scale_changed(double p_value) {
	Node3D *object = held_object;
	if (syncing_controls || object == nullptr) {
		return;
	}
	object->set_scale(Vector3(1, 1, 1) * (real_t)p_value);
	scale_value->set_text(vformat("%.3f", p_value));
}

// The preview clip is paused: advance the modifier stack so an edit shows at once.
void CharacterEditor::refresh_skeleton() {
	if (body.is_valid()) {
		skeleton()->advance(0.0);
	}
}

void CharacterEditor::sync_object_controls() {
	Node3D *object = held_object;
	if (object == nullptr) {
		return;
	}
	syncing_controls = true;
	for (int axis = 0; axis < 3; axis++) {
		position_sliders[axis]->set_value(object->get_position()[axis]);
		position_values[axis]->set_text(vformat("%+.3f", (double)object->get_position()[axis]));
		rotation_sliders[axis]->set_value(object->get_rotation_degrees()[axis]);
		rotation_values[axis]->set_text(vformat("%+.1f", (double)object->get_rotation_degrees()[axis]));
	}
	scale_slider->set_value(object->get_scale().x);
	scale_value->set_text(vformat("%.3f", (double)object->get_scale().x));
	object_path_field->set_text(current_object_path);
	preset_path_field->set_text(current_pose_path);
	syncing_controls = false;
}

// ---- picking and ring dragging ----------------------------------------------------------------------------------------------------------------------------------

// The nearest gizmo joint or segment within the pick radius, or an empty name.
StringName CharacterEditor::bone_at_screen_position(const Vector2 &p_position) const {
	int closest = -1;
	double closest_distance = CHARACTER_PICK_RADIUS_PIXELS;
	Skeleton3D *bones = skeleton();
	for (const int bone : visible_bone_indices) {
		const Vector3 at = bones->to_global(bones->get_bone_global_pose(bone).origin);
		if (camera->is_position_behind(at)) {
			continue;
		}
		const double distance = camera->unproject_position(at).distance_to(p_position);
		if (distance < closest_distance) {
			closest_distance = distance;
			closest = bone;
		}
		const int parent = bones->get_bone_parent(bone);
		if (parent < 0 || parent >= bones->get_bone_count()) {
			continue;
		}
		const Vector3 parent_at = bones->to_global(bones->get_bone_global_pose(parent).origin);
		if (camera->is_position_behind(parent_at)) {
			continue;
		}
		const double segment = screen_segment_distance(p_position, camera->unproject_position(parent_at), camera->unproject_position(at));
		if (segment < closest_distance) {
			closest_distance = segment;
			closest = bone;
		}
	}
	return closest < 0 ? StringName() : StringName(bones->get_bone_name(closest));
}

bool CharacterEditor::select_character_bone_at(const Vector2 &p_position) {
	const StringName bone = bone_at_screen_position(p_position);
	if (bone == StringName()) {
		return false;
	}
	select_bone(bone, true);
	status_label->set_text(vformat("%s selected; drag an X, Y, or Z ring", display_bone_name(selected_bone)));
	return true;
}

bool CharacterEditor::begin_ring_drag(const Vector2 &p_position) {
	const int selected = skeleton()->find_bone(selected_bone);
	bool shown = false;
	for (const int bone : visible_bone_indices) {
		shown = shown || bone == selected;
	}
	if (selected < 0 || !shown || modifier.get() == nullptr) {
		return false;
	}
	const Transform3D pose = skeleton()->get_bone_global_pose(selected);
	const Vector3 center = skeleton()->to_global(pose.origin);
	const Basis bone_basis = pose.basis.orthonormalized();
	const double ring_scale = rotation_ring_scale(selected_bone);
	const double ring_radius = ROTATION_RING_RADIUS * ring_scale;
	const Vector3 ray_origin = camera->project_ray_origin(p_position);
	const Vector3 ray_direction = camera->project_ray_normal(p_position);
	int best_axis = -1;
	double best_error = RING_PICK_TOLERANCE * MAX(ring_scale, 0.6);
	Vector3 best_hit, best_normal;
	for (int axis = 0; axis < 3; axis++) {
		if (!axis_ring_toggles[axis]->is_pressed()) {
			continue;
		}
		const Vector3 world_axis = skeleton()->get_global_basis().xform(bone_basis.get_column(axis)).normalized();
		Vector3 hit;
		if (!Plane(world_axis, center).intersects_ray(ray_origin, ray_direction, &hit)) {
			continue;
		}
		const double error = std::abs((double)hit.distance_to(center) - ring_radius);
		if (error < best_error) {
			best_error = error;
			best_axis = axis;
			best_hit = hit;
			best_normal = world_axis;
		}
	}
	if (best_axis < 0) {
		return false;
	}
	drag_axis = best_axis;
	drag_center = center;
	drag_plane_normal = best_normal;
	drag_start_vector = (best_hit - center).normalized();
	drag_start_rotation = modifier->get_bone_rotation(selected_bone);
	const char *axes[3] = { "X", "Y", "Z" };
	status_label->set_text(vformat("Dragging %s %s axis", display_bone_name(selected_bone), axes[drag_axis]));
	return true;
}

void CharacterEditor::drag_rotation_ring(const Vector2 &p_position) {
	Vector3 hit;
	if (!Plane(drag_plane_normal, drag_center).intersects_ray(camera->project_ray_origin(p_position), camera->project_ray_normal(p_position), &hit)) {
		return;
	}
	const Vector3 current = (hit - drag_center).normalized();
	if (current.is_zero_approx()) {
		return;
	}
	const double angle = drag_start_vector.signed_angle_to(current, drag_plane_normal);
	set_bone_axis_from_gizmo(selected_bone, drag_axis, (double)drag_start_rotation[drag_axis] + Math::rad_to_deg(angle));
}

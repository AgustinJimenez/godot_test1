// CharacterEditor: the pose library - an index of saved presets with thumbnails. The preset JSON stays the source of truth.
#include "character_editor_native.h"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/input_event_magnify_gesture.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/text_server.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/templates/sort_array.hpp>

#include <cmath>

using namespace godot;

namespace {

const char *LIBRARY_PATH = "user://character_editor_pose_library.json";
const char *PREVIEW_DIRECTORY = "user://character_editor_pose_previews";
const double LIVE_PREVIEW_DISTANCE_FACTOR = 2.35;
const double THUMBNAIL_DISTANCE_FACTOR = 1.15;
const double BUTTON_ROTATION_STEP = Math_PI / 12.0;
const double BUTTON_ZOOM_FACTOR = 0.88;
const double BUTTON_REPEAT_DELAY = 0.3;
const double BUTTON_REPEAT_INTERVAL = 0.06;

struct ByName {
	bool operator()(const Dictionary &a, const Dictionary &b) const { return String(a["name"]) < String(b["name"]); }
};

Variant parsed_file(const String &p_path) {
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		return Variant();
	}
	return JSON::parse_string(file->get_as_text());
}

// The object a preset holds: its first attachment's, or the single field of older files.
String object_of(const Dictionary &p_data) {
	const Array attachments = p_data.get("attachments", Array());
	if (!attachments.is_empty() && attachments[0].get_type() == Variant::DICTIONARY) {
		return Dictionary(attachments[0]).get("object_scene", "");
	}
	return p_data.get("object_scene", "");
}

Vector3 preview_direction() {
	return Vector3(1.0, 0.65, 1.0).normalized();
}

Ref<Environment> preview_environment() {
	Ref<Environment> environment;
	environment.instantiate();
	environment->set_background(Environment::BG_COLOR);
	environment->set_bg_color(Color(0.018, 0.028, 0.042));
	environment->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
	environment->set_ambient_light_color(Color(0.55, 0.62, 0.72));
	environment->set_ambient_light_energy(1.25);
	return environment;
}

DirectionalLight3D *key_light() {
	DirectionalLight3D *light = memnew(DirectionalLight3D);
	light->set_rotation_degrees(Vector3(-42, -32, 0));
	light->set_param(Light3D::PARAM_ENERGY, 1.8);
	return light;
}

Node3D *instantiate_object(const Ref<PackedScene> &p_scene) {
	Node *instance = p_scene->instantiate();
	Node3D *object = Object::cast_to<Node3D>(instance);
	if (object == nullptr && instance != nullptr) {
		memdelete(instance);
	}
	return object;
}

} // namespace

void CharacterEditor::setup_library() {
	pose_library_close_button->connect("pressed", callable_mp(this, &CharacterEditor::close_library));
	pose_library_browse_button->connect("pressed", callable_mp(this, &CharacterEditor::on_library_browse_pressed));
	pose_library_load_button->connect("pressed", callable_mp(this, &CharacterEditor::load_selected_pose));
	pose_library_search->connect("text_changed", callable_mp(this, &CharacterEditor::rebuild_grid));
	pose_library_viewport_container->connect("gui_input", callable_mp(this, &CharacterEditor::on_preview_gui_input));
	pose_library_viewport_container->set_default_cursor_shape(Control::CURSOR_DRAG);
	connect_preview_control(pose_library_rotate_left, "rotate_left");
	connect_preview_control(pose_library_rotate_right, "rotate_right");
	connect_preview_control(pose_library_rotate_up, "rotate_up");
	connect_preview_control(pose_library_rotate_down, "rotate_down");
	connect_preview_control(pose_library_zoom_out, "zoom_out");
	connect_preview_control(pose_library_zoom_in, "zoom_in");
	preview_control_timer = memnew(Timer);
	preview_control_timer->set_one_shot(true);
	preview_control_timer->connect("timeout", callable_mp(this, &CharacterEditor::on_preview_control_timeout));
	add_child(preview_control_timer);
	setup_live_preview();
	add_library_pose("res://actors/player/flashlight_grip_pose.json");
	add_library_pose("res://actors/player/rusty_knife_grip_pose.json");
	load_persisted_paths();
	rebuild_grid();
}

void CharacterEditor::open_library() {
	rebuild_grid();
	pose_library_overlay->show();
	String initial = current_pose_path;
	if (find_entry(initial).is_empty() && !library_entries.empty()) {
		initial = library_entries[0]["path"];
	}
	if (!initial.is_empty()) {
		select_card(initial);
	}
	generate_missing_previews();
	pose_library_search->grab_focus();
}

void CharacterEditor::close_library() {
	pose_library_overlay->hide();
	preview_dragging = false;
	stop_preview_control();
}

void CharacterEditor::register_saved_pose(const String &p_path) {
	add_library_pose(localize_resource_path(p_path));
	save_library_paths();
	if (pose_library_overlay->is_visible()) {
		rebuild_grid();
	}
}

void CharacterEditor::capture_object_preview(const String &p_path) {
	DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(PREVIEW_DIRECTORY));
	render_object_preview(p_path, preview_path(p_path), callable_mp(this, &CharacterEditor::object_preview_captured).bind(p_path));
}

void CharacterEditor::object_preview_captured(int p_error, const String &p_path) {
	if (pose_library_overlay->is_visible()) {
		update_cached_preview(p_path);
	}
}

void CharacterEditor::setup_live_preview() {
	WorldEnvironment *world = memnew(WorldEnvironment);
	world->set_environment(preview_environment());
	pose_library_viewport->add_child(world);
	Camera3D *preview_camera = memnew(Camera3D);
	preview_camera->set_fov(36.0);
	pose_library_viewport->add_child(preview_camera);
	preview_camera->set_current(true);
	live_camera = preview_camera;
	pose_library_viewport->add_child(key_light());
	OmniLight3D *fill = memnew(OmniLight3D);
	fill->set_param(Light3D::PARAM_ENERGY, 2.2);
	pose_library_viewport->add_child(fill);
	live_fill_light = fill;
}

void CharacterEditor::show_live_preview(const String &p_path) {
	if (Node3D *previous = live_preview_root) {
		memdelete(previous);
	}
	const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(read_object_path(p_path));
	if (scene.is_null()) {
		return;
	}
	Node3D *instance = instantiate_object(scene);
	if (instance == nullptr) {
		return;
	}
	Node3D *root = memnew(Node3D);
	live_preview_root = root;
	pose_library_viewport->add_child(root);
	root->add_child(instance);
	const AABB bounds = object_bounds(instance);
	if (bounds.size.is_zero_approx()) {
		return;
	}
	instance->set_position(instance->get_position() - bounds.get_center());
	preview_extent = MAX((double)bounds.size.x, MAX((double)bounds.size.y, (double)bounds.size.z));
	preview_distance = preview_extent * LIVE_PREVIEW_DISTANCE_FACTOR;
	preview_yaw = 0.0;
	preview_pitch = 0.0;
	preview_dragging = false;
	root->set_rotation(Vector3());
	if (OmniLight3D *fill = live_fill_light) {
		fill->set_position(Vector3((real_t)-preview_extent, (real_t)preview_extent, (real_t)preview_extent));
		fill->set_param(Light3D::PARAM_RANGE, preview_extent * 5.0);
	}
	update_live_preview_camera();
}

void CharacterEditor::on_preview_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	const Ref<InputEventMouseMotion> motion = p_event;
	const Ref<InputEventMagnifyGesture> magnify = p_event;
	if (button.is_valid()) {
		const MouseButton index = button->get_button_index();
		if (index == MOUSE_BUTTON_LEFT) {
			preview_dragging = button->is_pressed();
			pose_library_viewport_container->accept_event();
		} else if (button->is_pressed() && (index == MOUSE_BUTTON_WHEEL_UP || index == MOUSE_BUTTON_WHEEL_DOWN)) {
			zoom_live_preview(index == MOUSE_BUTTON_WHEEL_UP ? BUTTON_ZOOM_FACTOR : 1.0 / BUTTON_ZOOM_FACTOR);
			pose_library_viewport_container->accept_event();
		}
	} else if (motion.is_valid() && preview_dragging) {
		rotate_live_preview(-(double)motion->get_relative().y * 0.01, -(double)motion->get_relative().x * 0.01);
		pose_library_viewport_container->accept_event();
	} else if (magnify.is_valid()) {
		zoom_live_preview(1.0 / MAX((double)magnify->get_factor(), 0.01));
		pose_library_viewport_container->accept_event();
	}
}

void CharacterEditor::rotate_live_preview(double p_pitch, double p_yaw) {
	preview_yaw += p_yaw;
	preview_pitch = CLAMP(preview_pitch + p_pitch, -Math::deg_to_rad(85.0), Math::deg_to_rad(85.0));
	if (Node3D *root = live_preview_root) {
		root->set_rotation(Vector3((real_t)preview_pitch, (real_t)preview_yaw, 0.0));
	}
}

void CharacterEditor::connect_preview_control(Button *p_button, const StringName &p_action) {
	p_button->connect("button_down", callable_mp(this, &CharacterEditor::start_preview_control).bind(p_action));
	p_button->connect("button_up", callable_mp(this, &CharacterEditor::stop_preview_control));
}

void CharacterEditor::start_preview_control(const StringName &p_action) {
	held_preview_action = p_action;
	apply_preview_control(p_action);
	preview_control_timer->set_one_shot(true);
	preview_control_timer->start(BUTTON_REPEAT_DELAY);
}

void CharacterEditor::stop_preview_control() {
	held_preview_action = StringName();
	if (preview_control_timer != nullptr) {
		preview_control_timer->stop();
	}
}

void CharacterEditor::on_preview_control_timeout() {
	if (held_preview_action == StringName()) {
		return;
	}
	apply_preview_control(held_preview_action);
	preview_control_timer->set_one_shot(false);
	preview_control_timer->start(BUTTON_REPEAT_INTERVAL);
}

void CharacterEditor::apply_preview_control(const StringName &p_action) {
	if (p_action == StringName("rotate_left")) {
		rotate_live_preview(0.0, -BUTTON_ROTATION_STEP);
	} else if (p_action == StringName("rotate_right")) {
		rotate_live_preview(0.0, BUTTON_ROTATION_STEP);
	} else if (p_action == StringName("rotate_up")) {
		rotate_live_preview(-BUTTON_ROTATION_STEP, 0.0);
	} else if (p_action == StringName("rotate_down")) {
		rotate_live_preview(BUTTON_ROTATION_STEP, 0.0);
	} else if (p_action == StringName("zoom_out")) {
		zoom_live_preview(1.0 / BUTTON_ZOOM_FACTOR);
	} else if (p_action == StringName("zoom_in")) {
		zoom_live_preview(BUTTON_ZOOM_FACTOR);
	}
}

void CharacterEditor::zoom_live_preview(double p_factor) {
	preview_distance = CLAMP(preview_distance * p_factor, preview_extent * 1.15, preview_extent * 6.0);
	update_live_preview_camera();
}

void CharacterEditor::update_live_preview_camera() {
	if (Camera3D *preview_camera = live_camera) {
		preview_camera->set_position(preview_direction() * (real_t)preview_distance);
		preview_camera->look_at(Vector3());
	}
}

// Renders the preset's object in a viewport of its own and saves it after two drawn frames. p_done is called with the Error first.
void CharacterEditor::render_object_preview(const String &p_pose, const String &p_output, const Callable &p_done) {
	const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(read_object_path(p_pose));
	if (scene.is_null()) {
		p_done.call((int)ERR_CANT_OPEN);
		return;
	}
	Node3D *instance = instantiate_object(scene);
	if (instance == nullptr) {
		p_done.call((int)ERR_INVALID_DATA);
		return;
	}
	instance->set_rotation_degrees(instance->get_rotation_degrees() + read_thumbnail_rotation(p_pose));
	SubViewport *viewport = memnew(SubViewport);
	viewport->set_size(Vector2i(384, 240));
	viewport->set_update_mode(SubViewport::UPDATE_ALWAYS);
	viewport->set_use_own_world_3d(true);
	add_child(viewport);
	WorldEnvironment *world = memnew(WorldEnvironment);
	world->set_environment(preview_environment());
	viewport->add_child(world);
	viewport->add_child(instance);
	const AABB bounds = object_bounds(instance);
	if (bounds.size.is_zero_approx()) {
		viewport->queue_free();
		p_done.call((int)ERR_INVALID_DATA);
		return;
	}
	const Vector3 target = bounds.get_center();
	const double extent = MAX((double)bounds.size.x, MAX((double)bounds.size.y, (double)bounds.size.z));
	Camera3D *shot = memnew(Camera3D);
	shot->set_fov(36.0);
	shot->set_position(target + preview_direction() * (real_t)extent * (real_t)THUMBNAIL_DISTANCE_FACTOR);
	viewport->add_child(shot);
	shot->look_at(target);
	shot->set_current(true);
	viewport->add_child(key_light());
	OmniLight3D *fill = memnew(OmniLight3D);
	fill->set_position(target + Vector3((real_t)-extent, (real_t)extent, (real_t)extent));
	fill->set_param(Light3D::PARAM_RANGE, extent * 5.0);
	fill->set_param(Light3D::PARAM_ENERGY, 2.2);
	viewport->add_child(fill);
	RenderingServer::get_singleton()->connect("frame_post_draw", callable_mp(this, &CharacterEditor::preview_first_draw).bind(viewport, p_output, p_done), CONNECT_ONE_SHOT);
}

void CharacterEditor::preview_first_draw(SubViewport *p_viewport, const String &p_output, const Callable &p_done) {
	// (deferred: connecting from inside the signal would fire again on this same frame)
	callable_mp((Object *)RenderingServer::get_singleton(), &Object::connect)
			.call_deferred(StringName("frame_post_draw"), callable_mp(this, &CharacterEditor::preview_second_draw).bind(p_viewport, p_output, p_done), (uint32_t)CONNECT_ONE_SHOT);
}

void CharacterEditor::preview_second_draw(SubViewport *p_viewport, const String &p_output, const Callable &p_done) {
	const Ref<Image> image = p_viewport->get_texture()->get_image();
	const Error result = image.is_valid() ? image->save_png(ProjectSettings::get_singleton()->globalize_path(p_output)) : ERR_CANT_CREATE;
	p_viewport->queue_free();
	p_done.call((int)result);
}

String CharacterEditor::read_object_path(const String &p_pose) {
	const Variant parsed = parsed_file(p_pose);
	return parsed.get_type() == Variant::DICTIONARY ? object_of(parsed) : String();
}

Vector3 CharacterEditor::read_thumbnail_rotation(const String &p_pose) {
	const Variant parsed = parsed_file(p_pose);
	if (parsed.get_type() != Variant::DICTIONARY) {
		return Vector3();
	}
	const Array values = Dictionary(parsed).get("thumbnail_rotation_degrees", Array());
	if (values.size() < 3) {
		return Vector3();
	}
	return Vector3((real_t)(double)values[0], (real_t)(double)values[1], (real_t)(double)values[2]);
}

AABB CharacterEditor::object_bounds(Node3D *p_root) {
	AABB combined;
	bool any = false;
	const Transform3D inverse = p_root->get_global_transform().affine_inverse();
	const TypedArray<Node> parts = p_root->find_children("*", "MeshInstance3D", true, false);
	for (int64_t i = 0; i < parts.size(); i++) {
		MeshInstance3D *part = Object::cast_to<MeshInstance3D>((Object *)parts[i]);
		if (part->get_mesh().is_null()) {
			continue;
		}
		const AABB bounds = (inverse * part->get_global_transform()).xform(part->get_aabb());
		combined = any ? combined.merge(bounds) : bounds;
		any = true;
	}
	return combined;
}

void CharacterEditor::add_library_pose(const String &p_path) {
	if (p_path.is_empty() || !FileAccess::file_exists(p_path)) {
		return;
	}
	for (Dictionary &entry : library_entries) {
		if (String(entry["path"]) == p_path) {
			entry.merge(read_pose_metadata(p_path), true);
			return;
		}
	}
	Dictionary entry = read_pose_metadata(p_path);
	entry["path"] = p_path;
	library_entries.push_back(entry);
}

Dictionary CharacterEditor::read_pose_metadata(const String &p_path) {
	Dictionary result;
	result["name"] = p_path.get_file().get_basename().replace("_", " ").capitalize();
	result["object"] = "Unknown object";
	result["animation"] = "";
	const Variant parsed = parsed_file(p_path);
	if (parsed.get_type() == Variant::DICTIONARY) {
		const Dictionary data = parsed;
		const String object = object_of(data);
		if (!object.is_empty()) {
			result["object"] = object.get_file().get_basename().replace("_", " ").capitalize();
		}
		result["animation"] = String(data.get("animation", ""));
	}
	return result;
}

void CharacterEditor::load_persisted_paths() {
	if (!FileAccess::file_exists(LIBRARY_PATH)) {
		return;
	}
	const Variant parsed = parsed_file(LIBRARY_PATH);
	if (parsed.get_type() == Variant::ARRAY) {
		const Array paths = parsed;
		for (int64_t i = 0; i < paths.size(); i++) {
			add_library_pose(paths[i]);
		}
	}
}

void CharacterEditor::save_library_paths() {
	Array paths;
	for (const Dictionary &entry : library_entries) {
		paths.append(entry["path"]);
	}
	const Ref<FileAccess> file = FileAccess::open(LIBRARY_PATH, FileAccess::WRITE);
	if (file.is_valid()) {
		file->store_string(JSON::stringify(paths, "  ") + String("\n"));
	}
}

String CharacterEditor::preview_path(const String &p_pose) {
	return String(PREVIEW_DIRECTORY).path_join(p_pose.md5_text() + String(".png"));
}

Ref<Texture2D> CharacterEditor::load_preview(const String &p_pose) {
	const String user_preview = preview_path(p_pose);
	if (FileAccess::file_exists(user_preview)) {
		const Ref<Image> image = Image::load_from_file(ProjectSettings::get_singleton()->globalize_path(user_preview));
		if (image.is_valid() && !image->is_empty()) {
			return ImageTexture::create_from_image(image);
		}
	}
	const String builtin = vformat("res://assets/ui/pose_previews/%s.png", p_pose.get_file().get_basename());
	if (ResourceLoader::get_singleton()->exists(builtin)) {
		return ResourceLoader::get_singleton()->load(builtin);
	}
	return Ref<Texture2D>();
}

void CharacterEditor::generate_missing_previews() {
	if (generating_previews) {
		return;
	}
	generating_previews = true;
	DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(PREVIEW_DIRECTORY));
	preview_queue_index = 0;
	generate_next_preview();
}

// One at a time: the script awaited each render before the next.
void CharacterEditor::generate_next_preview() {
	while (preview_queue_index < (int64_t)library_entries.size()) {
		const String path = library_entries[preview_queue_index]["path"];
		preview_queue_index++;
		if (load_preview(path).is_valid()) {
			continue;
		}
		render_object_preview(path, preview_path(path), callable_mp(this, &CharacterEditor::preview_generated).bind(path));
		return;
	}
	generating_previews = false;
}

void CharacterEditor::preview_generated(int p_error, const String &p_path) {
	if (p_error == OK) {
		update_cached_preview(p_path);
	}
	generate_next_preview();
}

void CharacterEditor::update_cached_preview(const String &p_path) {
	if (preview_textures.has(p_path)) {
		if (TextureRect *texture = preview_textures[p_path]) {
			texture->set_texture(load_preview(p_path));
		}
	}
}

void CharacterEditor::rebuild_grid(const String &p_query) {
	const TypedArray<Node> children = pose_library_grid->get_children();
	for (int64_t i = 0; i < children.size(); i++) {
		Object *child = children[i];
		child->call("free");
	}
	card_buttons.clear();
	preview_textures.clear();
	const String query = pose_library_search->get_text().strip_edges().to_lower();
	std::vector<Dictionary> filtered;
	for (const Dictionary &entry : library_entries) {
		const String haystack = (String(entry["name"]) + String(" ") + String(entry["object"]) + String(" ") + String(entry["animation"])).to_lower();
		if (query.is_empty() || haystack.contains(query)) {
			filtered.push_back(entry);
		}
	}
	SortArray<Dictionary, ByName> sorter;
	if (!filtered.empty()) {
		sorter.sort(filtered.data(), (int64_t)filtered.size());
	}
	for (const Dictionary &entry : filtered) {
		add_card(entry);
	}
	update_card_highlights();
}

void CharacterEditor::add_card(const Dictionary &p_entry) {
	const String path = p_entry["path"];
	Button *card = memnew(Button);
	card->set_custom_minimum_size(Vector2(205, 176));
	card->set_tooltip_text(path);
	card->connect("pressed", callable_mp(this, &CharacterEditor::select_card).bind(path));
	pose_library_grid->add_child(card);
	card_buttons[path] = card;
	VBoxContainer *content = memnew(VBoxContainer);
	content->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	content->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	content->set_offset(SIDE_LEFT, 8);
	content->set_offset(SIDE_TOP, 8);
	content->set_offset(SIDE_RIGHT, -8);
	content->set_offset(SIDE_BOTTOM, -8);
	card->add_child(content);
	TextureRect *preview = memnew(TextureRect);
	preview->set_custom_minimum_size(Vector2(0, 112));
	preview->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	preview->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
	preview->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
	preview->set_texture(load_preview(path));
	content->add_child(preview);
	preview_textures[path] = preview;
	for (int line = 0; line < 2; line++) {
		Label *label = memnew(Label);
		label->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		label->set_text(p_entry[line == 0 ? "name" : "object"]);
		if (line == 1) {
			label->set_modulate(Color(0.68, 0.76, 0.86));
		}
		label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
		content->add_child(label);
	}
}

void CharacterEditor::select_card(const String &p_path) {
	const Dictionary entry = find_entry(p_path);
	if (entry.is_empty()) {
		return;
	}
	selected_library_pose = p_path;
	pose_library_load_button->set_disabled(false);
	pose_library_preview_name->set_text(entry["name"]);
	pose_library_preview_details->set_text(vformat("%s\n%s", entry["object"], entry["animation"]));
	update_card_highlights();
	show_live_preview(p_path);
}

void CharacterEditor::update_card_highlights() {
	for (const KeyValue<String, ObjectRef<Button>> &entry : card_buttons) {
		if (Button *card = entry.value) {
			card->set_modulate(entry.key == selected_library_pose ? Color(0.55, 0.78, 1.0) : Color(1, 1, 1));
		}
	}
}

Dictionary CharacterEditor::find_entry(const String &p_path) const {
	for (const Dictionary &entry : library_entries) {
		if (String(entry["path"]) == p_path) {
			return entry;
		}
	}
	return Dictionary();
}

void CharacterEditor::load_selected_pose() {
	if (!find_entry(selected_library_pose).is_empty() && load_pose_from_path(selected_library_pose, true)) {
		register_saved_pose(selected_library_pose);
		close_library();
	}
}

// ObjectLibrary and UassetClipViewer.
#include "tool_viewers_native.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/button_group.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/grid_container.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/line_edit.hpp>
#include <godot_cpp/classes/option_button.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/scene_tree_timer.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>
#include <cstdio>
#include <cstring>

using namespace godot;

namespace {

const double MIN_ORBIT_DISTANCE = 0.5;
const double MAX_ORBIT_DISTANCE = 20.0;
const double ORBIT_SENSITIVITY = 0.008;
const char *CLIP_DIR = "res://assets/animations/unreal/";

} // namespace

// ── the object library ──

void ObjectLibrary::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_catalog", "catalog"), &ObjectLibrary::set_catalog);
	ClassDB::bind_method(D_METHOD("get_catalog"), &ObjectLibrary::get_catalog);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "catalog", PROPERTY_HINT_RESOURCE_TYPE, "ObjectCatalog"), "set_catalog", "get_catalog");
	ClassDB::bind_method(D_METHOD("_on_filter_changed", "text"), &ObjectLibrary::on_filter_changed);
	ClassDB::bind_method(D_METHOD("_on_category_selected", "index"), &ObjectLibrary::on_category_selected);
	ClassDB::bind_method(D_METHOD("_copy_selected_path"), &ObjectLibrary::copy_selected_path);
	ClassDB::bind_method(D_METHOD("_restore_copy_text"), &ObjectLibrary::restore_copy_text);
	ClassDB::bind_method(D_METHOD("_zoom", "factor"), &ObjectLibrary::zoom);
	ClassDB::bind_method(D_METHOD("_reset_view"), &ObjectLibrary::reset_view);
	ClassDB::bind_method(D_METHOD("_select_entry", "entry"), &ObjectLibrary::select_entry);
}

Node3D *ObjectLibrary::model() const {
	return model_id == 0 ? nullptr : Object::cast_to<Node3D>(ObjectDB::get_instance(model_id));
}

void ObjectLibrary::_ready() {
	at<Camera3D>("Camera")->set_current(true);
	at<LineEdit>("UI/Sidebar/Margin/VBox/Search")->connect("text_changed", Callable(this, "_on_filter_changed"));
	at<OptionButton>("UI/Sidebar/Margin/VBox/FilterRow/Category")->connect("item_selected", Callable(this, "_on_category_selected"));
	at<Button>("UI/Details/Margin/VBox/CopyPath")->connect("pressed", Callable(this, "_copy_selected_path"));
	at<Button>("UI/ViewportToolbar/Margin/Buttons/ZoomOut")->connect("pressed", Callable(this, "_zoom").bind(1.2));
	at<Button>("UI/ViewportToolbar/Margin/Buttons/ZoomIn")->connect("pressed", Callable(this, "_zoom").bind(0.82));
	at<Button>("UI/ViewportToolbar/Margin/Buttons/ResetView")->connect("pressed", Callable(this, "_reset_view"));
	setup_catalog();
}

void ObjectLibrary::setup_catalog() {
	Label *title = at<Label>("UI/Sidebar/Margin/VBox/Header/CatalogTitle");
	if (catalog.is_null()) {
		title->set_text("OBJECT LIBRARY");
		at<Label>("UI/Sidebar/Margin/VBox/Header/Count")->set_text("0 OBJECTS");
		return;
	}
	title->set_text(String(catalog->get("display_name")).to_upper());
	OptionButton *picker = at<OptionButton>("UI/Sidebar/Margin/VBox/FilterRow/Category");
	picker->clear();
	picker->add_item("All categories");
	picker->set_item_metadata(0, StringName());
	const Variant categories = catalog->call("categories");
	const Array list = categories;
	for (int64_t i = 0; i < list.size(); i++) {
		picker->add_item(list[i]);
		picker->set_item_metadata(picker->get_item_count() - 1, StringName(String(list[i])));
	}
	refresh_entries();
}

void ObjectLibrary::on_filter_changed(const String &) {
	refresh_entries();
}

void ObjectLibrary::on_category_selected(int64_t) {
	refresh_entries();
}

void ObjectLibrary::refresh_entries() {
	OptionButton *picker = at<OptionButton>("UI/Sidebar/Margin/VBox/FilterRow/Category");
	const StringName category = picker->get_selected_metadata();
	visible_entries = catalog->call("filtered", at<LineEdit>("UI/Sidebar/Margin/VBox/Search")->get_text(), category);
	GridContainer *grid = at<GridContainer>("UI/Sidebar/Margin/VBox/ObjectScroll/ObjectGrid");
	for (int i = 0; i < grid->get_child_count(); i++) {
		grid->get_child(i)->queue_free();
	}
	entry_buttons.clear();
	const bool still_visible = selected.is_valid() && visible_entries.has(selected);
	Ref<ButtonGroup> group;
	group.instantiate();
	for (int64_t i = 0; i < visible_entries.size(); i++) {
		const Ref<Resource> entry = visible_entries[i];
		Button *button = memnew(Button);
		button->set_custom_minimum_size(Vector2(154, 54));
		button->set_text(entry->get("display_name"));
		button->set_tooltip_text(String(", ").join(PackedStringArray(entry->get("tags"))));
		button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
		button->set_toggle_mode(true);
		button->set_button_group(group);
		button->connect("pressed", Callable(this, "_select_entry").bind(entry));
		grid->add_child(button);
		entry_buttons.push_back(button->get_instance_id());
	}
	at<Label>("UI/Sidebar/Margin/VBox/Header/Count")->set_text(vformat("%d OBJECT%s", visible_entries.size(), visible_entries.size() == 1 ? "" : "S"));
	if (!still_visible) {
		selected = Ref<Resource>();
		if (!visible_entries.is_empty()) {
			select_entry(visible_entries[0]);
		}
	} else {
		sync_button_selection();
	}
}

void ObjectLibrary::select_entry(const Ref<Resource> &p_entry) {
	const Ref<Resource> entry = p_entry; // (it may be the member itself)
	selected = entry;
	sync_button_selection();
	update_details();
	load_preview();
}

void ObjectLibrary::sync_button_selection() {
	for (size_t i = 0; i < entry_buttons.size(); i++) {
		if (Button *button = Object::cast_to<Button>(ObjectDB::get_instance(entry_buttons[i]))) {
			button->set_pressed_no_signal((int64_t)i < visible_entries.size() && Ref<Resource>(visible_entries[i]) == selected);
		}
	}
}

void ObjectLibrary::update_details() {
	Label *name = at<Label>("UI/Details/Margin/VBox/ObjectName");
	Label *category = at<Label>("UI/Details/Margin/VBox/Category");
	Label *tags = at<Label>("UI/Details/Margin/VBox/Tags");
	Label *path = at<Label>("UI/Details/Margin/VBox/Path");
	Button *copy = at<Button>("UI/Details/Margin/VBox/CopyPath");
	if (selected.is_null()) {
		name->set_text("No object selected");
		category->set_text("");
		tags->set_text("");
		path->set_text("");
		copy->set_disabled(true);
		return;
	}
	name->set_text(selected->get("display_name"));
	category->set_text(String(selected->get("category")).to_upper());
	tags->set_text(String("  ").join(PackedStringArray(selected->get("tags"))));
	const Ref<Resource> scene = selected->get("scene");
	path->set_text(scene->get_path());
	copy->set_disabled(false);
}

void ObjectLibrary::load_preview() {
	if (Node3D *old = model()) {
		memdelete(old);
	}
	model_id = 0;
	if (selected.is_null()) {
		return;
	}
	const Ref<PackedScene> scene = selected->get("scene");
	if (scene.is_null()) {
		return;
	}
	Node3D *made = Object::cast_to<Node3D>(scene->instantiate());
	if (made == nullptr) {
		return;
	}
	model_id = made->get_instance_id();
	at<Node3D>("ModelAnchor")->add_child(made);
	made->set_scale(Vector3(1, 1, 1) * (real_t)(double)selected->get("preview_scale"));
	made->set_rotation_degrees(selected->get("preview_rotation_degrees"));
	made->set_position(selected->get("preview_offset"));
	frame_model();
}

void ObjectLibrary::frame_model() {
	const AABB bounds = calculate_bounds();
	if (bounds.size.is_zero_approx()) {
		return;
	}
	const Vector3 centre = bounds.get_center();
	model()->set_position(model()->get_position() + Vector3(-centre.x, -bounds.position.y, -centre.z));
	const double diameter = MAX((double)bounds.size.x, MAX((double)bounds.size.y, (double)bounds.size.z));
	orbit_target = Vector3(0.0f, (real_t)MAX((double)bounds.size.y * 0.5, 0.15), 0.0f);
	framed_distance = CLAMP(diameter * 1.75, MIN_ORBIT_DISTANCE, MAX_ORBIT_DISTANCE);
	orbit_distance = framed_distance;
	const double radius = CLAMP(MAX((double)bounds.size.x, (double)bounds.size.z) * 0.7, 0.45, 3.0);
	at<Node3D>("Platform")->set_scale(Vector3((real_t)radius, 1.0f, (real_t)radius));
	reset_view();
}

AABB ObjectLibrary::calculate_bounds() const {
	AABB result;
	bool has_bounds = false;
	const Node3D *anchor = at<Node3D>("ModelAnchor");
	const TypedArray<Node> meshes = model()->find_children("*", "MeshInstance3D", true, false);
	for (int64_t i = 0; i < meshes.size(); i++) {
		MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>((Object *)meshes[i]);
		if (mesh->get_mesh().is_null()) {
			continue;
		}
		const Transform3D relative = anchor->get_global_transform().affine_inverse() * mesh->get_global_transform();
		const AABB box = relative.xform(mesh->get_aabb());
		result = has_bounds ? result.merge(box) : box;
		has_bounds = true;
	}
	return result;
}

void ObjectLibrary::_unhandled_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid()) {
		if (button->get_position().x <= at<Control>("UI/Sidebar")->get_size().x) {
			return;
		}
		if (button->get_button_index() == MOUSE_BUTTON_WHEEL_UP && button->is_pressed()) {
			zoom(0.88);
		} else if (button->get_button_index() == MOUSE_BUTTON_WHEEL_DOWN && button->is_pressed()) {
			zoom(1.14);
		} else if (button->get_button_index() == MOUSE_BUTTON_LEFT) {
			orbiting = button->is_pressed();
		}
		return;
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid() && orbiting) {
		orbit_yaw -= motion->get_relative().x * ORBIT_SENSITIVITY;
		orbit_pitch = CLAMP(orbit_pitch - motion->get_relative().y * ORBIT_SENSITIVITY, -1.2, 1.2);
		update_camera();
	}
}

void ObjectLibrary::zoom(double p_factor) {
	orbit_distance = CLAMP(orbit_distance * p_factor, MIN_ORBIT_DISTANCE, MAX_ORBIT_DISTANCE);
	update_camera();
}

void ObjectLibrary::reset_view() {
	orbit_yaw = 0.55;
	orbit_pitch = 0.18;
	orbit_distance = framed_distance;
	update_camera();
}

void ObjectLibrary::update_camera() {
	const double horizontal = std::cos(orbit_pitch);
	const Vector3 direction((real_t)(std::sin(orbit_yaw) * horizontal), (real_t)std::sin(orbit_pitch), (real_t)(std::cos(orbit_yaw) * horizontal));
	Camera3D *camera = at<Camera3D>("Camera");
	camera->set_global_position(orbit_target + direction * (real_t)orbit_distance);
	camera->look_at(orbit_target);
}

void ObjectLibrary::copy_selected_path() {
	if (selected.is_null()) {
		return;
	}
	const Ref<Resource> scene = selected->get("scene");
	if (scene.is_valid()) {
		DisplayServer::get_singleton()->clipboard_set(scene->get_path());
		at<Button>("UI/Details/Margin/VBox/CopyPath")->set_text("PATH COPIED");
		get_tree()->create_timer(1.0)->connect("timeout", Callable(this, "_restore_copy_text"));
	}
}

void ObjectLibrary::restore_copy_text() {
	at<Button>("UI/Details/Margin/VBox/CopyPath")->set_text("COPY RESOURCE PATH");
}

// ── the Unreal clip viewer ──

Ref<StandardMaterial3D> UassetClipViewer::flat(const Color &p_colour) {
	if (!materials.has(p_colour)) {
		Ref<StandardMaterial3D> material;
		material.instantiate();
		material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
		material->set_albedo(p_colour);
		materials[p_colour] = material;
	}
	return materials[p_colour];
}

// One colour a limb: arms blue (left) and red (right), legs teal (left) and orange (right), the trunk grey, the neck and head sand.
Ref<StandardMaterial3D> UassetClipViewer::limb_material(const String &p_bone) {
	Color colour(0.5f, 0.52f, 0.58f);
	const bool left = p_bone.ends_with("_l");
	const bool right = p_bone.ends_with("_r");
	if (p_bone.begins_with("clavicle") || p_bone.begins_with("upperarm") || p_bone.begins_with("lowerarm") || p_bone.begins_with("hand")) {
		colour = left ? Color(0.25f, 0.5f, 0.95f) : Color(0.9f, 0.25f, 0.25f);
	} else if (p_bone.begins_with("thigh") || p_bone.begins_with("calf") || p_bone.begins_with("foot") || p_bone.begins_with("ball")) {
		colour = left ? Color(0.1f, 0.65f, 0.6f) : Color(0.95f, 0.6f, 0.15f);
	} else if (p_bone.begins_with("neck") || p_bone == "head") {
		colour = Color(0.78f, 0.66f, 0.5f);
	} else if (p_bone == "pelvis") {
		colour = Color(0.4f, 0.4f, 0.45f);
	}
	(void)right;
	if (!limb_materials.has(colour)) {
		Ref<StandardMaterial3D> material;
		material.instantiate();
		material->set_albedo(colour);
		material->set_roughness(0.6);
		limb_materials[colour] = material;
	}
	return limb_materials[colour];
}

void UassetClipViewer::_ready() {
	String wanted;
	const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
	for (int i = 0; i < args.size(); i++) {
		const String arg = args[i];
		if (arg.begins_with("--clip=")) {
			wanted = arg.trim_prefix("--clip=");
		} else if (arg.begins_with("--shot=")) {
			shot = arg.trim_prefix("--shot=");
		} else if (arg.begins_with("--after=")) {
			shot_after = arg.trim_prefix("--after=").to_float();
		} else if (arg == "--side") {
			yaw = Math_PI * 0.5;
			pitch = 0.0;
		} else if (arg == "--front") {
			yaw = 0.0;
			pitch = 0.0;
		}
	}
	const PackedStringArray files = DirAccess::get_files_at(CLIP_DIR);
	for (int i = 0; i < files.size(); i++) {
		if (files[i].ends_with(".scn")) {
			clips.push_back(files[i].get_basename());
		}
	}
	clips.sort();
	if (clips.is_empty()) {
		UtilityFunctions::push_error(String("no clips in ") + String(CLIP_DIR));
		return;
	}
	if (!wanted.is_empty() && clips.has(wanted)) {
		index = clips.find(wanted);
	}
	WorldEnvironment *world = memnew(WorldEnvironment);
	Ref<Environment> environment;
	environment.instantiate();
	world->set_environment(environment);
	environment->set_background(Environment::BG_COLOR);
	environment->set_bg_color(Color(0.13f, 0.14f, 0.17f));
	add_child(world);
	camera = memnew(Camera3D);
	add_child(camera);
	camera->make_current();
	skeleton_lines = memnew(MeshInstance3D);
	skeleton_lines->set_as_top_level(true);
	add_child(skeleton_lines);
	body = memnew(Node3D);
	body->set_as_top_level(true);
	add_child(body);
	DirectionalLight3D *sun = memnew(DirectionalLight3D);
	sun->set_rotation_degrees(Vector3(-50.0f, 30.0f, 0.0f));
	sun->set("light_energy", 0.9);
	add_child(sun);
	environment->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
	environment->set_ambient_light_color(Color(0.7f, 0.72f, 0.8f));
	environment->set_ambient_light_energy(0.35);
	add_floor();
	CanvasLayer *layer = memnew(CanvasLayer);
	add_child(layer);
	label = memnew(Label);
	label->set_position(Vector2(12.0f, 10.0f));
	layer->add_child(label);
	load_clip(index);
}

void UassetClipViewer::add_floor() {
	PackedVector3Array points;
	PackedColorArray colours;
	for (int i = -20; i < 21; i++) {
		const Color shade = i != 0 ? Color(0.3f, 0.3f, 0.34f) : Color(0.55f, 0.55f, 0.6f);
		const float at = (float)(i * 0.5);
		for (const Vector3 &point : { Vector3(at, 0.0f, -10.0f), Vector3(at, 0.0f, 10.0f), Vector3(-10.0f, 0.0f, at), Vector3(10.0f, 0.0f, at) }) {
			points.push_back(point);
			colours.push_back(shade);
		}
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = points;
	arrays[Mesh::ARRAY_COLOR] = colours;
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_LINES, arrays);
	MeshInstance3D *grid = memnew(MeshInstance3D);
	grid->set_mesh(mesh);
	grid->set_material_override(flat(Color(0.32f, 0.33f, 0.38f)));
	add_child(grid);
}

void UassetClipViewer::apply_speed() {
	player->set_speed_scale(paused ? 0.0 : speed);
}

void UassetClipViewer::load_clip(int64_t p_index) {
	if (Node *old = Object::cast_to<Node>(ObjectDB::get_instance(clip_id))) {
		old->queue_free();
	}
	index = Math::posmod(p_index, (int64_t)clips.size());
	const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(String(CLIP_DIR) + clips[index] + String(".scn"));
	Node *clip = scene->instantiate();
	clip_id = clip->get_instance_id();
	add_child(clip);
	skeleton = Object::cast_to<Skeleton3D>((Object *)clip->find_children("*", "Skeleton3D", true, false)[0]);
	player = Object::cast_to<AnimationPlayer>((Object *)clip->find_children("*", "AnimationPlayer", true, false)[0]);
	pelvis = skeleton->find_bone("pelvis");
	const String animation = player->get_animation_list()[0];
	player->get_animation(animation)->set_loop_mode(Animation::LOOP_LINEAR);
	player->play(animation);
	apply_speed();
	time = 0.0;
	build_body();
}

void UassetClipViewer::_unhandled_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid() && motion->get_button_mask().has_flag(MOUSE_BUTTON_MASK_LEFT)) {
		yaw -= motion->get_relative().x * 0.008;
		pitch = CLAMP(pitch + motion->get_relative().y * 0.005, -1.4, 1.4);
	}
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->is_pressed()) {
		if (button->get_button_index() == MOUSE_BUTTON_WHEEL_UP) {
			distance = CLAMP(distance * 0.92, 0.8, 12.0);
		} else if (button->get_button_index() == MOUSE_BUTTON_WHEEL_DOWN) {
			distance = CLAMP(distance * 1.08, 0.8, 12.0);
		}
	}
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || key->is_echo() || player == nullptr) {
		return;
	}
	switch (key->get_keycode()) {
		case KEY_RIGHT:
			load_clip(index + 1);
			break;
		case KEY_LEFT:
			load_clip(index - 1);
			break;
		case KEY_SPACE:
			paused = !paused;
			apply_speed();
			break;
		case KEY_UP:
			speed = MIN(speed * 1.25, 4.0);
			apply_speed();
			break;
		case KEY_DOWN:
			speed = MAX(speed * 0.8, 0.05);
			apply_speed();
			break;
		case KEY_M:
			show_body = !show_body;
			break;
		case KEY_L:
			show_lines = !show_lines;
			break;
		case KEY_F:
			follow = !follow;
			break;
		case KEY_S:
			yaw = Math_PI * 0.5;
			pitch = 0.0;
			break;
		case KEY_A:
			yaw = 0.0;
			pitch = 0.0;
			break;
		default:
			break;
	}
}

void UassetClipViewer::_process(double p_delta) {
	time += p_delta;
	if (skeleton == nullptr) {
		return;
	}
	Vector3 target(0.0f, 0.9f, 0.0f);
	if (follow && pelvis >= 0) {
		const Vector3 at = skeleton->get_global_transform().xform(skeleton->get_bone_global_pose(pelvis).origin);
		target = Vector3(at.x, 0.9f, at.z);
	}
	Vector3 offset(0.0f, 0.0f, (real_t)distance);
	offset = Basis(Vector3(1, 0, 0), (real_t)-pitch).xform(offset);
	offset = Basis(Vector3(0, 1, 0), (real_t)yaw).xform(offset);
	camera->look_at_from_position(target + offset, target);
	draw_skeleton();
	pose_body();
	skeleton_lines->set_visible(show_lines);
	body->set_visible(show_body);
	char text[400];
	snprintf(text, sizeof(text), "%s   %.2f / %.2f s   speed %.2f   (Left/Right clip, Space pause, Up/Down speed, F follow %s, drag turn, wheel zoom, S side, A front)", clips[index].utf8().get_data(),
			player->get_current_animation_position(), player->get_current_animation_length(), paused ? 0.0 : speed, follow ? "on" : "off");
	label->set_text(String::utf8(text));
	if (!shot.is_empty() && time >= shot_after) {
		get_viewport()->get_texture()->get_image()->save_png(shot);
		UtilityFunctions::print("CLIP_VIEWER saved ", shot);
		get_tree()->quit(0);
	}
}

void UassetClipViewer::draw_skeleton() {
	Dictionary by_colour;
	const Transform3D world = skeleton->get_global_transform();
	for (int i = 0; i < skeleton->get_bone_count(); i++) {
		const int parent = skeleton->get_bone_parent(i);
		if (parent < 0) {
			continue;
		}
		const String name = skeleton->get_bone_name(i);
		Color colour(1, 1, 1);
		if (name.ends_with("_l")) {
			colour = Color(0.35f, 0.65f, 1.0f);
		} else if (name.ends_with("_r")) {
			colour = Color(1.0f, 0.45f, 0.4f);
		}
		if (name.begins_with("ik_") || name.contains("twist") || name.contains("corrective") || name.begins_with("interaction") || name == "center_of_mass") {
			colour = colour.darkened(0.6f);
		}
		PackedVector3Array points = by_colour.get(colour, PackedVector3Array());
		points.push_back(world.xform(skeleton->get_bone_global_pose(parent).origin));
		points.push_back(world.xform(skeleton->get_bone_global_pose(i).origin));
		by_colour[colour] = points;
	}
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	const Array colours = by_colour.keys();
	for (int64_t c = 0; c < colours.size(); c++) {
		Array arrays;
		arrays.resize(Mesh::ARRAY_MAX);
		arrays[Mesh::ARRAY_VERTEX] = by_colour[colours[c]];
		mesh->add_surface_from_arrays(Mesh::PRIMITIVE_LINES, arrays);
		mesh->surface_set_material(mesh->get_surface_count() - 1, flat(colours[c]));
	}
	skeleton_lines->set_mesh(mesh);
}

void UassetClipViewer::build_body() {
	// the body's radius by the bone a segment ends at (metres): a capsule-and-ball mannequin along the skeleton
	static const struct {
		const char *bone;
		double radius;
	} RADII[] = { { "pelvis", 0.11 }, { "spine_01", 0.1 }, { "spine_02", 0.1 }, { "spine_03", 0.11 }, { "spine_04", 0.11 }, { "spine_05", 0.1 }, { "neck_01", 0.045 }, { "neck_02", 0.04 },
		{ "head", 0.075 }, { "clavicle_l", 0.04 }, { "clavicle_r", 0.04 }, { "upperarm_l", 0.05 }, { "upperarm_r", 0.05 }, { "lowerarm_l", 0.04 }, { "lowerarm_r", 0.04 }, { "hand_l", 0.035 },
		{ "hand_r", 0.035 }, { "thigh_l", 0.08 }, { "thigh_r", 0.08 }, { "calf_l", 0.058 }, { "calf_r", 0.058 }, { "foot_l", 0.045 }, { "foot_r", 0.045 }, { "ball_l", 0.035 },
		{ "ball_r", 0.035 } };
	for (int i = 0; i < body->get_child_count(); i++) {
		body->get_child(i)->queue_free();
	}
	segments.clear();
	for (int i = 0; i < skeleton->get_bone_count(); i++) {
		const String name = skeleton->get_bone_name(i);
		const int parent = skeleton->get_bone_parent(i);
		double radius = -1.0;
		for (const auto &entry : RADII) {
			if (name == String(entry.bone)) {
				radius = entry.radius;
			}
		}
		if (parent < 0 || radius < 0.0 || String(skeleton->get_bone_name(parent)) == "root") {
			continue;
		}
		const Ref<StandardMaterial3D> skin = limb_material(name);
		MeshInstance3D *cylinder = memnew(MeshInstance3D);
		Ref<CylinderMesh> tube;
		tube.instantiate();
		tube->set_height(1.0);
		tube->set_top_radius(radius);
		tube->set_bottom_radius(radius);
		tube->set_radial_segments(16);
		tube->set_rings(1);
		cylinder->set_mesh(tube);
		cylinder->set_material_override(skin);
		body->add_child(cylinder);
		MeshInstance3D *joint = memnew(MeshInstance3D);
		Ref<SphereMesh> ball;
		ball.instantiate();
		ball->set_radius(radius);
		ball->set_height(radius * 2.0);
		ball->set_radial_segments(16);
		ball->set_rings(8);
		joint->set_mesh(ball);
		joint->set_material_override(skin);
		body->add_child(joint);
		segments.push_back({ parent, i, (uint64_t)cylinder->get_instance_id(), (uint64_t)joint->get_instance_id(), name == "head" });
	}
}

void UassetClipViewer::pose_body() {
	const Transform3D world = skeleton->get_global_transform();
	for (const Segment &segment : segments) {
		const Vector3 a = world.xform(skeleton->get_bone_global_pose(segment.parent).origin);
		const Vector3 b = world.xform(skeleton->get_bone_global_pose(segment.bone).origin);
		Node3D *cylinder = Object::cast_to<Node3D>(ObjectDB::get_instance(segment.cylinder));
		Node3D *joint = Object::cast_to<Node3D>(ObjectDB::get_instance(segment.joint));
		if (cylinder == nullptr || joint == nullptr) {
			continue;
		}
		if (segment.head) { // a ball a head's height above the neck's end, along the neck
			const Vector3 up = (b - a).normalized();
			cylinder->set_visible(false);
			joint->set_global_position(b + up * 0.09f);
			continue;
		}
		const Vector3 along = b - a;
		const double length = along.length();
		if (length < 0.001) {
			cylinder->set_visible(false);
			continue;
		}
		cylinder->set_visible(true);
		const Vector3 y = along / (real_t)length;
		const Vector3 forward(0, 0, -1);
		const Vector3 x = y.cross(std::abs(y.dot(forward)) < 0.9f ? forward : Vector3(1, 0, 0)).normalized();
		const Vector3 z = x.cross(y);
		cylinder->set_global_transform(Transform3D(Basis(x, y * (real_t)length, z), (a + b) * 0.5f));
		joint->set_global_position(b);
	}
}

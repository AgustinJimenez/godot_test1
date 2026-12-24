#include "lab_clip_viewer_native.h"

#include "arm_clearance_native.h"
#include "foot_ik_modifier_native.h"
#include "gvhmr_pack_native.h"
#include "human_avatar_native.h"
#include "lab_check_native.h"
#include "lab_stage_native.h"

#include <godot_cpp/classes/capsule_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/world_boundary_shape3d.hpp>

using namespace godot;

// The clip it opens on when it is there, else the first generated one.
const char *const DEFAULT_CLIP = "Idle_Stand_00";
// Where converted videos are (tools/gvhmr/video_to_json.py): a folder per category, listed under Imported.
const char *const CONVERTED_DIR = "E:/repo/gvhmr_work/converted";

String ClipViewer::entry_text(const String &p_clip, const char *p_key, const String &p_default) const {
	return entries.has(p_clip) ? String(entry(p_clip).get(p_key, p_default)) : p_default;
}

void ClipViewer::_ready() {
	seconds = options.number("seconds", 2.6);
	viewer = !options.has("reel") && !options.has("report");
	shot_dir = options.text("shotdir");
	shot_clips = options.list("only");
	if (options.has("yaw")) {
		yaw = Math::deg_to_rad(options.number("yaw", 0.0));
	}
	if (options.has("pitch")) {
		pitch = Math::deg_to_rad(options.number("pitch", 0.0));
	}
	distance = options.number("dist", distance);
	spin = options.number("spin", 0.0);
	const PackedStringArray views = options.list("views");
	for (int i = 0; i < views.size(); i++) {
		const PackedStringArray parts = views[i].split(":");
		shot_views.push_back(Vector2(parts[0].to_float(), parts.size() > 1 ? parts[1].to_float() : 0.0));
	}

	Node *root = nullptr;
	if (options.has("target")) { // a character's json
		const Dictionary manifest = JSON::parse_string(FileAccess::get_file_as_string(options.text("target")));
		root = lab_scene(manifest["model_path"]);
		add_child(root);
		roles = manifest["humanoid_map"];
	} else { // the foot IK lab's character
		Dictionary look_of;
		look_of["gender"] = "male";
		look_of["clothes"] = "villager";
		root = HumanAvatar::build(look_of, 1, false);
		character = Object::cast_to<Node3D>(root);
		if (viewer) {
			attach_ik_host();
		} else {
			add_child(root);
		}
	}
	character = Object::cast_to<Node3D>(root);
	skeleton = Object::cast_to<Skeleton3D>(root->find_child("Skeleton3D", true, false));
	if (!options.has("target")) {
		if (options.has("bare")) { // the body mesh alone: is it the pose that is bent, or the garment over it?
			for (MeshInstance3D *mesh : clip_meshes(root)) {
				mesh->set_visible(String(mesh->get_name()).ends_with("body"));
			}
		}
		roles = lab_roles(skeleton);
	}
	lab_sun(this, Vector3(-45.0, 30.0, 0.0));
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_size(Vector2(40.0, 40.0));
	floor_mesh = lab_mesh(this, plane);
	camera = memnew(Camera3D);
	add_child(camera);
	camera->make_current();
	CanvasLayer *layer = memnew(CanvasLayer);
	label = memnew(Label);
	label->set_position(Vector2(20.0, 20.0));
	label->add_theme_font_size_override("font_size", 34);
	layer->add_child(label);
	add_child(layer);
	player = memnew(AnimationPlayer);
	root->add_child(player);
	player->set_root_node(player->get_path_to(skeleton->get_parent())); // (the tracks are "Skeleton3D:bone")
	library.instantiate();
	list_clips(library);
	player->add_animation_library("", library);
	if (!viewer) {
		next_of_reel();
		return;
	}

	for (const ClipGait &one : ClipGaitPanel::gaits()) {
		if (entries.has(one.reference)) {
			Dictionary made;
			made["name"] = one.name;
			made["category"] = entry_text(one.reference, "category", "Walk");
			made["rating"] = "reel-only";
			made["hands"] = one.hands;
			made["prompt"] = vformat("Generated natively from a gait profile fitted to %s (no source clip is played). Cadence and step width are parameters.", one.reference);
			entries[one.name] = made;
			clips.push_back(one.name);
		}
	}
	tune_arm_clearance();
	if (ik_host != nullptr) {
		install_ik();
	}
	raw = memnew(ClipRawSkeleton);
	raw->set_visible(options.text("raw", "0") == "1");
	character->set_visible(!raw->is_visible());
	add_child(raw);
	build_viewer(layer);
	if (!options.text("meshclip").is_empty()) {
		task = mesh_clip_report(options.text("meshclip"));
		return;
	}
	if (!options.text("measure").is_empty()) {
		task = measure_clips(options.list("measure"));
		return;
	}
	String initial = options.text("clip", DEFAULT_CLIP);
	if (!entries.has(initial)) {
		initial = ClipGaitPanel::gaits()[0].name;
	}
	if (!shot_dir.is_empty() && !shot_clips.is_empty()) {
		initial = shot_clips[0];
	}
	if (entries.has(initial)) {
		select_clip(initial);
	} else if (source_picker->get_item_count() > 0) {
		fill_source(0);
	}
}

// The clips of the pack; for the reel they are retargeted at once.
void ClipViewer::list_clips(const Ref<AnimationLibrary> &p_library) {
	const String prefix = options.text("prefix", viewer ? "" : "HY_");
	const PackedStringArray only = options.list("only");
	const Array catalog = GvhmrPack::catalog();
	for (int i = 0; i < catalog.size(); i++) {
		const Dictionary one = catalog[i];
		const String name = one["name"];
		if (!name.begins_with(prefix)) {
			continue;
		}
		if (viewer) {
			entries[name] = one;
			clips.push_back(name);
		} else if (only.is_empty() ? String(one["rating"]) == "usable" : only.has(name)) {
			const Ref<Animation> clip = GvhmrPack::retarget(GvhmrPack::source_path(one), skeleton, roles, GvhmrPack::options_of(one));
			p_library->add_animation(name, clip);
			if (options.has("report")) {
				report_hips(name, clip);
			}
			clips.push_back(name);
		}
	}
	if (!viewer) {
		return;
	}
	const PackedStringArray extra = options.text("extra").split(";", false);
	for (int i = 0; i < extra.size(); i++) {
		const PackedStringArray pair = extra[i].split("=", true, 1);
		if (pair.size() == 2) {
			Dictionary one;
			one["name"] = pair[0];
			one["category"] = "Crouch";
			one["rating"] = "reference";
			one["in_place"] = true;
			one["hands"] = "relaxed";
			one["loop"] = false;
			one["json_path"] = pair[1];
			entries[pair[0]] = one;
			clips.push_back(pair[0]);
		}
	}
	const String root = options.text("converted", CONVERTED_DIR);
	const PackedStringArray folders = DirAccess::get_directories_at(root);
	for (int i = 0; i < folders.size(); i++) {
		const String &category = folders[i];
		const bool kimodo = category.begins_with("Kimodo");
		const PackedStringArray files = DirAccess::get_files_at(root.path_join(category));
		for (int j = 0; j < files.size(); j++) {
			const String name = files[j].get_basename();
			if (files[j].get_extension() != "json" || files[j].ends_with("_contacts.json") || entries.has(name)) {
				continue;
			}
			Dictionary one;
			one["name"] = name;
			one["category"] = category;
			one["rating"] = "converted";
			one["in_place"] = options.text("inplace", "1") != "0";
			one["hands"] = options.text("hands", kimodo ? "relaxed_thumb" : "relaxed");
			one["loop"] = options.text("loop", "1") != "0";
			one["straighten_legs"] = options.text("legs", "1") != "0" && !kimodo;
			one["stance_trim"] = options.number("trim", 3.0);
			one["json_path"] = root.path_join(category).path_join(files[j]);
			one["prompt"] = vformat("A video made by H3 and turned into motion by GVHMR (%s). Shown in place and looped%s.", category, name.to_lower().begins_with("idle") ? "" : "; the walk's travel is removed");
			entries[name] = one;
			clips.push_back(name);
		}
	}
}

// The hips' height along a clip, and how far its end is from its start (a loop pops by that much).
void ClipViewer::report_hips(const String &p_name, const Ref<Animation> &p_clip) const {
	for (int track = 0; track < p_clip->get_track_count(); track++) {
		if (p_clip->track_get_type(track) != Animation::TYPE_POSITION_3D) {
			continue;
		}
		double low = 1e9, high = -1e9, first = 0.0, last = 0.0;
		for (int key = 0; key < p_clip->track_get_key_count(track); key++) {
			last = Vector3(p_clip->track_get_key_value(track, key)).y;
			first = key == 0 ? last : first;
			low = MIN(low, last);
			high = MAX(high, last);
		}
		UtilityFunctions::print(vformat("REPORT %s hips y %.2f..%.2f, first %.2f, last %.2f, loop pop %.2f m", p_name, low, high, first, last, Math::abs(last - first)));
		return;
	}
}

void ClipViewer::tune_arm_clearance() {
	ArmClearance *arms = Object::cast_to<ArmClearance>(skeleton->get_node_or_null("ArmClearance"));
	if (arms == nullptr) {
		return;
	}
	if (options.text("armclear", "1") == "0") {
		arms->set_active(false);
	}
	arms->set_body_scale(options.number("armbody", arms->get_body_scale()));
	arms->set_arm_scale(options.number("armarm", arms->get_arm_scale()));
	arms->set_clearance(options.number("armmargin", arms->get_clearance()));
	arms->set_attack_rate(options.number("attack", arms->get_attack_rate()));
	arms->set_release_rate(options.number("release", arms->get_release_rate()));
	arms->set_thumb_radius(options.number("thumbr", arms->get_thumb_radius()));
	arms->set_thumb_omega(options.number("thumbomega", arms->get_thumb_omega()));
	arms->set_thumb_attack_rate(options.number("thumbattack", arms->get_thumb_attack_rate()));
	arms->set_thumb_release_rate(options.number("thumbrelease", arms->get_thumb_release_rate()));
	arms->set_max_thumb_deg(options.number("thumbmax", arms->get_max_thumb_deg()));
}

// ---- the foot IK: the character goes under a body on a collision floor, through a stub that answers what a PlayerBody would

void ClipViewer::attach_ik_host() {
	ik_host = memnew(CharacterBody3D);
	ik_host->set_collision_layer(0);
	ik_host->set_collision_mask(1);
	Ref<CapsuleShape3D> capsule;
	capsule.instantiate();
	capsule->set_radius(0.35);
	capsule->set_height(1.8);
	CollisionShape3D *shape = memnew(CollisionShape3D);
	shape->set_shape(capsule);
	shape->set_position(Vector3(0.0, 0.9, 0.0));
	ik_host->add_child(shape);
	ik_body = memnew(ClipBodyStub);
	ik_body->set_name("Body");
	ik_host->add_child(ik_body);
	ik_body->add_child(character);
	ik_body->character = character;
	add_child(ik_host);
	StaticBody3D *ground = memnew(StaticBody3D);
	CollisionShape3D *plane = memnew(CollisionShape3D);
	plane->set_shape(memnew(WorldBoundaryShape3D));
	ground->add_child(plane);
	add_child(ground);
}

void ClipViewer::install_ik() {
	ik_body->humanoid_map = roles;
	ik_body->anim_player = player;
	ik = memnew(FootIKV2Modifier);
	ik->set_name("FootIKV2");
	ik->set_player_body(ik_body);
	ik->set_enabled(options.text("ik", "0") == "1");
	if (options.has("ankleh")) {
		ik->set_ankle_height(options.number("ankleh", -1.0));
	}
	skeleton->add_child(ik);
}

void ClipViewer::toggle_ik(const Variant &p_on) {
	ik->set_enabled(p_on);
	ik->reset_state();
}

// How fast a converted clip travels, in m/s: it is shown in place, but the IK tells a stance from a step by the body's speed.
double ClipViewer::clip_speed(const String &p_clip) {
	const auto known = clip_speeds.find(p_clip);
	if (known != clip_speeds.end()) {
		return known->second;
	}
	double found = 0.0;
	const String path = entry_text(p_clip, "json_path");
	if (!path.is_empty()) {
		const Variant data = JSON::parse_string(FileAccess::get_file_as_string(path));
		const Dictionary motion = data.get_type() == Variant::DICTIONARY ? Dictionary(data) : Dictionary();
		const Array travel = motion.get("transl", Array());
		if (travel.size() > 1) {
			const Array first = travel[0], last = travel[travel.size() - 1];
			const Vector2 moved(double(last[0]) - double(first[0]), double(last[2]) - double(first[2]));
			found = moved.length() / ((double(motion["frames"]) - 1.0) / double(motion["fps"]));
		}
	}
	return clip_speeds[p_clip] = found;
}

void ClipViewer::_physics_process(double) {
	if (ik_host == nullptr) {
		return;
	}
	// The body really walks: the IK plants a foot in the world, and under a body that stands still the clip's foot would drag back and look like a stretched leg to it.
	ik_host->set_velocity(Vector3(0.0, -1.0, index >= 0 && index < (int)clips.size() ? clip_speed(clips[index]) : 0.0)); // (the avatar looks along +z)
	ik_host->move_and_slide();
	const Vector3 at = ik_host->get_global_position();
	floor_mesh->set_global_position(Vector3(Math::snapped(at.x, 10.0), 0.0, Math::snapped(at.z, 10.0)));
}

// ---- each frame

void ClipViewer::_process(double p_delta) {
	const bool playing = viewer && player->get_current_animation() != String();
	if (playing) {
		if (!scrubbing) {
			scrub_updating = true; // (the slider follows the clip: its own signal must not seek back)
			scrub->set_max(player->get_current_animation_length());
			scrub->set_value(player->get_current_animation_position());
			scrub_updating = false;
		}
		scrub_label->set_text(vformat("%.2f / %.2f s", player->get_current_animation_position(), player->get_current_animation_length()));
	}
	if (viewer && options.text("knees", "0") != "0") {
		knee_time += p_delta;
		if (knee_time > 5.0) {
			knee_report();
		} else if (knee_time > 0.5) {
			knee_sample();
		}
	}
	yaw += Math::deg_to_rad(spin) * p_delta;
	if (viewer && !pause->is_pressed()) {
		if (walk->is_active()) {
			walk->sample(p_delta);
			head_sway->sample(p_delta, walk_panel->value("head_sway"));
		}
		if (idle) {
			head_sway->sample(p_delta, idle_panel->value("head_sway"));
			arm_swing->sample(p_delta, idle_panel->value("arm_swing"));
			look->sample(p_delta, idle_panel->value("glance"));
			idle_panel->glance_button->set_disabled(look->playing);
			const double breath = idle->update(player);
			if (breath > 0.0) {
				show_duration(breath);
			}
		}
	}
	refresh_variation_info();
	if (playing && gait->is_visible()) {
		gait->update_readout(player->get_current_animation_position(), clips[index] == gait->clip_name());
	}
	const bool show_raw = viewer && raw->is_visible();
	if (show_raw) {
		raw->update_pose(pause->is_pressed() ? 0.0 : p_delta);
	}
	if (viewer && !shot_dir.is_empty() && !shot_clips.is_empty()) {
		shoot(p_delta);
	}
	if (!viewer) {
		time += p_delta;
		if (time >= seconds) {
			next_of_reel();
		}
	}
	const Skeleton3D *seen = show_raw ? raw->skeleton : skeleton;
	if (seen != nullptr && seen->get_bone_count() > 0) {
		const Vector3 hips = seen->get_global_transform().xform(seen->get_bone_global_pose(0).origin);
		focus = focus.lerp(Vector3(hips.x, CLAMP(hips.y, 0.8, 2.5), hips.z), CLAMP(p_delta * 5.0, 0.0, 1.0));
	}
	const Vector3 away = viewer ? Vector3(Math::sin(yaw) * Math::cos(pitch), Math::sin(pitch), Math::cos(yaw) * Math::cos(pitch)) * distance : Vector3(2.6, 0.5, 3.4);
	camera->look_at_from_position(focus + away, focus);
}

void ClipViewer::next_of_reel() {
	index += 1;
	time = 0.0;
	if (index >= (int)clips.size()) {
		UtilityFunctions::print("REEL_MARKS ", JSON::stringify(marks));
		get_tree()->quit();
		return;
	}
	const String name = clips[index];
	marks.push_back(Array::make(name, Math::snapped(index * seconds, 0.01)));
	label->set_text(name);
	player->play(name);
	const double length = player->get_animation(name)->get_length();
	player->set_speed_scale(length > seconds ? MAX(length / seconds, 0.5) : 1.0);
}

void ClipViewer::_unhandled_input(const Ref<InputEvent> &p_event) {
	if (!viewer) {
		return;
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	const Ref<InputEventMouseButton> button = p_event;
	if (motion.is_valid() && (motion->get_button_mask().has_flag(MOUSE_BUTTON_MASK_LEFT) || motion->get_button_mask().has_flag(MOUSE_BUTTON_MASK_MIDDLE))) {
		yaw -= motion->get_relative().x * 0.008;
		pitch = CLAMP(pitch + motion->get_relative().y * 0.008, -1.2, 1.4);
	} else if (button.is_valid() && button->is_pressed()) {
		if (button->get_button_index() == MOUSE_BUTTON_WHEEL_UP) {
			distance = MAX(distance * 0.9, 0.8);
		} else if (button->get_button_index() == MOUSE_BUTTON_WHEEL_DOWN) {
			distance = MIN(distance * 1.1, 14.0);
		}
	}
}

void ClipViewer::_unhandled_key_input(const Ref<InputEvent> &p_event) {
	if (viewer && p_event->is_pressed() && !p_event->is_echo() && !clips.empty()) {
		if (p_event->is_action("ui_right")) {
			step(1);
		} else if (p_event->is_action("ui_left")) {
			step(-1);
		}
	}
}

// ---- pictures

void ClipViewer::picture(const String &p_name) const {
	DirAccess::make_dir_recursive_absolute(shot_dir);
	lab_picture(this, shot_dir.path_join(p_name));
}

void ClipViewer::shoot(double p_delta) {
	shot_time += p_delta;
	if (!shot_views.empty()) {
		if (shot_time < 1.0) {
			return;
		}
		if (view_frame == 0) {
			player->set_speed_scale(0.0); // (frozen: every view has the same pose)
		}
		const int k = view_frame / 3;
		if (k >= (int)shot_views.size()) {
			get_tree()->quit();
			return;
		}
		if (view_frame % 3 == 0) {
			yaw = Math::deg_to_rad(shot_views[k].x);
			pitch = Math::deg_to_rad(shot_views[k].y);
		} else if (view_frame % 3 == 2) {
			picture(vformat("%s_v%d_yaw%d_pitch%d.png", clips[index], k, (int)Math::round(shot_views[k].x), (int)Math::round(shot_views[k].y)));
		}
		view_frame += 1;
		return;
	}
	const double when[3] = { 0.4, 1.0, 1.6 };
	if (shot_taken < 3 && shot_time >= when[shot_taken]) {
		picture(vformat("%s_%d_yaw%d.png", clips[index], shot_taken, (int)Math::round(Math::rad_to_deg(yaw))));
		shot_taken += 1;
	}
	if (shot_time >= 2.0) {
		const int next = shot_clips.find(clips[index]) + 1;
		shot_time = 0.0;
		shot_taken = 0;
		if (next >= shot_clips.size()) {
			get_tree()->quit();
		} else {
			select_clip(shot_clips[next]);
		}
	}
}

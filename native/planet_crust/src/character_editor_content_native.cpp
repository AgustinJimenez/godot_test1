// CharacterEditor: the animation packages and the imports.
#include "character_editor_native.h"

#include "character_catalog_native.h"
#include "gvhmr_pack_native.h"
#include "humanoid_retargeter_native.h"
#include "rig_map_native.h"

#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/engine_debugger.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/popup_menu.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/resource_saver.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/templates/sort_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

const char *PACKAGE_DIRECTORY = "res://assets/animations/packages";
const char *GVHMR_GROUP = "GVHMR pack (generated)"; // clips made from generated video, retargeted on demand
const int MENU_CREATE = 0;
const int MENU_RENAME = 1;
const int MENU_DELETE = 2;

struct PackageOrder {
	bool operator()(const Ref<CharacterAnimationPackage> &a, const Ref<CharacterAnimationPackage> &b) const {
		return a->get_display_name().naturalnocasecmp_to(b->get_display_name()) < 0;
	}
};

bool usable(const Dictionary &p_entry) {
	const String rating = p_entry["rating"];
	return rating == "ok" || rating == "usable";
}

StringName gvhmr_clip(const Dictionary &p_entry) {
	return String("gvhmr__") + String(p_entry["name"]).to_snake_case();
}

} // namespace

// ---- packages ---------------------------------------------------------------------------------------------------------------------------------------------------

void CharacterEditor::setup_packages() {
	DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(PACKAGE_DIRECTORY));
	load_packages();
	PopupMenu *popup = animation_package_menu->get_popup();
	popup->add_item("New package", MENU_CREATE);
	popup->add_item("Rename package", MENU_RENAME);
	popup->add_separator();
	popup->add_item("Delete package", MENU_DELETE);
	popup->connect("id_pressed", callable_mp(this, &CharacterEditor::on_package_menu_action));
	animation_package_name_dialog->connect("confirmed", callable_mp(this, &CharacterEditor::on_package_name_confirmed));
	animation_package_delete_dialog->connect("confirmed", callable_mp(this, &CharacterEditor::on_package_delete_confirmed));
	refresh_package_selection();
}

Dictionary CharacterEditor::package_groups() {
	clip_display_names.clear();
	Dictionary result;
	for (const Ref<CharacterAnimationPackage> &package : packages) {
		Array clips;
		const PackedStringArray sources = package->get_source_paths();
		for (int64_t i = 0; i < sources.size(); i++) {
			const StringName clip = clip_name_for_path(package, sources[i]);
			clips.append(clip);
			clip_display_names[clip] = sources[i].get_file().get_basename();
		}
		result[StringName(package->get_display_name())] = clips;
	}
	Array gvhmr;
	const Array catalog = GvhmrPack::catalog();
	for (int64_t i = 0; i < catalog.size(); i++) {
		const Dictionary entry = catalog[i];
		if (usable(entry)) {
			const StringName clip = gvhmr_clip(entry);
			gvhmr.append(clip);
			clip_display_names[clip] = vformat("%s [%s]", entry["name"], entry["rating"]);
		}
	}
	if (!gvhmr.is_empty()) {
		result[StringName(GVHMR_GROUP)] = gvhmr;
	}
	return result;
}

String CharacterEditor::animation_display_name(const StringName &p_clip) const {
	return clip_display_names.get(p_clip, p_clip);
}

void CharacterEditor::select_package_group(const StringName &p_group) {
	selected_package = find_package(p_group);
	refresh_package_selection();
}

void CharacterEditor::refresh_package_selection() {
	const bool editable = selected_package.is_valid();
	import_animation_button->set_disabled(!editable || import_in_progress);
	PopupMenu *popup = animation_package_menu->get_popup();
	popup->set_item_disabled(popup->get_item_index(MENU_RENAME), !editable);
	popup->set_item_disabled(popup->get_item_index(MENU_DELETE), !editable);
}

StringName CharacterEditor::add_package_source(const String &p_path) {
	if (selected_package.is_null()) {
		return StringName();
	}
	PackedStringArray sources = selected_package->get_source_paths();
	if (!sources.has(p_path)) {
		sources.push_back(p_path);
		selected_package->set_source_paths(sources);
		save_package(selected_package);
	}
	return clip_name_for_path(selected_package, p_path);
}

void CharacterEditor::ensure_group_loaded(const StringName &p_group) {
	if (p_group == StringName(GVHMR_GROUP)) {
		ensure_gvhmr_loaded();
		return;
	}
	const Ref<CharacterAnimationPackage> package = find_package(p_group);
	if (package.is_null()) {
		return;
	}
	bool changed = false;
	const PackedStringArray sources = package->get_source_paths();
	for (int64_t i = 0; i < sources.size(); i++) {
		const StringName clip = clip_name_for_path(package, sources[i]);
		if (custom_clips.has(clip)) {
			continue;
		}
		const Ref<Animation> animation = retarget_animation_source(sources[i]);
		if (animation.is_valid()) {
			custom_clips[clip] = animation;
			changed = true;
		}
	}
	if (changed) {
		rebuild_custom_clip_library();
	}
}

void CharacterEditor::ensure_gvhmr_loaded() {
	bool changed = false;
	const Array catalog = GvhmrPack::catalog();
	for (int64_t i = 0; i < catalog.size(); i++) {
		const Dictionary entry = catalog[i];
		const StringName clip = gvhmr_clip(entry);
		if (!usable(entry) || custom_clips.has(clip)) {
			continue;
		}
		// (the same options as the game: every flag, a derived entry's source clip)
		custom_clips[clip] = GvhmrPack::retarget(GvhmrPack::source_path(entry), skeleton(), gvhmr_humanoid_map(), GvhmrPack::options_of(entry));
		changed = true;
	}
	if (changed) {
		rebuild_custom_clip_library();
	}
}

// role -> bone name for the current character: its own map when it has one, otherwise the skeleton's prefix + role names.
Dictionary CharacterEditor::gvhmr_humanoid_map() const {
	Dictionary map = body->get_humanoid_map();
	if (!map.is_empty()) {
		return map;
	}
	map = Dictionary();
	const Variant prefix_value = HumanoidRetargeter::detect_bone_prefix(skeleton());
	if (prefix_value.get_type() == Variant::NIL) {
		return map;
	}
	const String prefix = prefix_value;
	for (int bone = 0; bone < skeleton()->get_bone_count(); bone++) {
		const String name = skeleton()->get_bone_name(bone);
		if (name.begins_with(prefix)) {
			map[name.substr(prefix.length())] = name;
		}
	}
	return map;
}

StringName CharacterEditor::clip_name_for_path(const Ref<CharacterAnimationPackage> &p_package, const String &p_path) {
	return vformat("%s__%s", p_package->get_package_id(), p_path.get_file().get_basename().to_snake_case());
}

void CharacterEditor::packages_on_character_changed() {
	selected_package.unref();
	refresh_package_selection();
}

void CharacterEditor::load_packages() {
	packages.clear();
	package_paths.clear();
	const PackedStringArray files = DirAccess::get_files_at(PACKAGE_DIRECTORY);
	for (int64_t i = 0; i < files.size(); i++) {
		if (!files[i].ends_with(".tres")) {
			continue;
		}
		const String path = String(PACKAGE_DIRECTORY).path_join(files[i]);
		const Ref<CharacterAnimationPackage> package = ResourceLoader::get_singleton()->load(path);
		if (package.is_null() || package->get_package_id().is_empty() || package->get_display_name().strip_edges().is_empty()) {
			continue;
		}
		packages.push_back(package);
		package_paths[package->get_package_id()] = path;
	}
	sort_packages();
}

void CharacterEditor::sort_packages() {
	SortArray<Ref<CharacterAnimationPackage>, PackageOrder> sorter;
	if (!packages.empty()) {
		sorter.sort(packages.data(), (int64_t)packages.size());
	}
}

void CharacterEditor::on_package_menu_action(int p_action) {
	if (p_action == MENU_CREATE) {
		package_dialog_mode = MENU_CREATE;
		open_package_name_dialog("Create animation package", "");
	} else if (p_action == MENU_RENAME && selected_package.is_valid()) {
		package_dialog_mode = MENU_RENAME;
		open_package_name_dialog("Rename animation package", selected_package->get_display_name());
	} else if (p_action == MENU_DELETE && selected_package.is_valid()) {
		animation_package_delete_dialog->set_text(vformat("Delete package '%s'?\nImported source files will be kept.", selected_package->get_display_name()));
		animation_package_delete_dialog->popup_centered();
	}
}

void CharacterEditor::open_package_name_dialog(const String &p_title, const String &p_value) {
	animation_package_name_dialog->set_title(p_title);
	animation_package_name_field->set_text(p_value);
	animation_package_name_dialog->popup_centered();
	animation_package_name_field->call_deferred("grab_focus");
	animation_package_name_field->call_deferred("select_all");
}

void CharacterEditor::on_package_name_confirmed() {
	const String name = animation_package_name_field->get_text().strip_edges();
	if (name.is_empty()) {
		status_label->set_text("Package name cannot be empty");
		return;
	}
	const Ref<CharacterAnimationPackage> existing = find_package(name);
	if (existing.is_valid() && existing != selected_package) {
		status_label->set_text(vformat("An animation package named '%s' already exists", name));
		return;
	}
	if (is_reserved_package_name(name)) {
		status_label->set_text(vformat("'%s' is a read-only built-in package name", name));
		return;
	}
	if (package_dialog_mode == MENU_CREATE) {
		create_package(name);
	} else if (selected_package.is_valid()) {
		selected_package->set_display_name(name);
		save_package(selected_package);
		refresh_groups_and_select(name);
		status_label->set_text(vformat("Renamed animation package to %s", name));
	}
}

void CharacterEditor::create_package(const String &p_name) {
	Ref<CharacterAnimationPackage> package;
	package.instantiate();
	package->set_package_id(unique_package_id(p_name.to_snake_case()));
	package->set_display_name(p_name);
	const String path = String(PACKAGE_DIRECTORY).path_join(package->get_package_id() + String(".tres"));
	packages.push_back(package);
	package_paths[package->get_package_id()] = path;
	save_package(package);
	sort_packages();
	refresh_groups_and_select(p_name);
	status_label->set_text(vformat("Created animation package %s", p_name));
}

void CharacterEditor::on_package_delete_confirmed() {
	if (selected_package.is_null()) {
		return;
	}
	const Ref<CharacterAnimationPackage> deleted = selected_package;
	const String prefix = deleted->get_package_id() + String("__");
	if (String(current_animation).begins_with(prefix)) {
		set_animation(StringName());
	}
	const Array clips = custom_clips.keys();
	for (int64_t i = 0; i < clips.size(); i++) {
		if (String(clips[i]).begins_with(prefix)) {
			custom_clips.erase(clips[i]);
		}
	}
	rebuild_custom_clip_library();
	for (size_t i = 0; i < packages.size(); i++) {
		if (packages[i] == deleted) {
			packages.erase(packages.begin() + i);
			break;
		}
	}
	const String path = package_paths.get(deleted->get_package_id(), "");
	package_paths.erase(deleted->get_package_id());
	if (!path.is_empty()) {
		DirAccess::remove_absolute(ProjectSettings::get_singleton()->globalize_path(path));
	}
	selected_package.unref();
	if (body.is_valid()) {
		populate_animation_controls();
	}
	status_label->set_text(vformat("Deleted package %s; source files were kept", deleted->get_display_name()));
}

void CharacterEditor::refresh_groups_and_select(const String &p_group) {
	if (body.is_null()) {
		return;
	}
	populate_animation_controls();
	for (int i = 0; i < animation_group_picker->get_item_count(); i++) {
		if (String(animation_group_picker->get_item_metadata(i)) == p_group) {
			animation_group_picker->select(i);
			on_animation_group_selected(i);
			return;
		}
	}
}

void CharacterEditor::save_package(const Ref<CharacterAnimationPackage> &p_package) {
	const Error error = ResourceSaver::get_singleton()->save(p_package, String(package_paths.get(p_package->get_package_id(), "")));
	if (error != OK) {
		status_label->set_text(vformat("Could not save package: %s", UtilityFunctions::error_string(error)));
	}
}

Ref<CharacterAnimationPackage> CharacterEditor::find_package(const String &p_name) const {
	for (const Ref<CharacterAnimationPackage> &package : packages) {
		if (package->get_display_name() == p_name) {
			return package;
		}
	}
	return Ref<CharacterAnimationPackage>();
}

bool CharacterEditor::is_reserved_package_name(const String &p_name) {
	if (p_name == "Base Pose" || body.is_null()) {
		return p_name == "Base Pose";
	}
	return body->get_animation_groups().has(StringName(p_name));
}

String CharacterEditor::unique_package_id(const String &p_candidate) const {
	const String base = !p_candidate.is_empty() ? p_candidate : String("animation_package");
	String result = base;
	int suffix = 2;
	while (package_paths.has(result)) {
		result = vformat("%s_%d", base, suffix);
		suffix++;
	}
	return result;
}

// ---- imports ----------------------------------------------------------------------------------------------------------------------------------------------------

void CharacterEditor::on_import_character_pressed() {
	import_mode = IMPORT_CHARACTER;
	open_import_dialog("Import character");
}

void CharacterEditor::on_import_animation_pressed() {
	if (selected_package.is_null()) {
		status_label->set_text("Create or select a user animation package before importing");
		return;
	}
	import_mode = IMPORT_ANIMATION;
	open_import_dialog(vformat("Import animation into %s", selected_package->get_display_name()));
}

// DisplayServer directly: FileDialog's use_native_dialog has a history of not opening the OS picker.
void CharacterEditor::open_import_dialog(const String &p_title) {
	DisplayServer *display = DisplayServer::get_singleton();
	if (display->has_feature(DisplayServer::FEATURE_NATIVE_DIALOG_FILE)) {
		const Error error = display->file_dialog_show(p_title, "", "", false, DisplayServer::FILE_DIALOG_MODE_OPEN_FILE, PackedStringArray({ "*.fbx,*.glb,*.gltf ; 3D models and animations" }),
				callable_mp(this, &CharacterEditor::on_native_import_file_selected));
		if (error == OK) {
			return;
		}
		status_label->set_text(vformat("Native file dialog failed (%s) - using built-in picker", UtilityFunctions::error_string(error)));
	}
	import_dialog->set_title(p_title);
	import_dialog->popup_centered_ratio(0.82);
}

void CharacterEditor::on_native_import_file_selected(bool p_status, const PackedStringArray &p_paths, int p_filter) {
	// (the native picker can close without raising this window on macOS, which reads as a freeze)
	DisplayServer::get_singleton()->window_move_to_foreground(get_window()->get_window_id());
	if (p_status && !p_paths.is_empty()) {
		on_import_file_selected(p_paths[0]);
	}
}

void CharacterEditor::on_import_file_selected(const String &p_path) {
	import_file(p_path, Callable());
}

void CharacterEditor::import_file(const String &p_path, const Callable &p_done) {
	import_in_progress = true;
	import_character_button->set_disabled(true);
	import_animation_button->set_disabled(true);
	status_label->set_text(vformat("Importing %s... this may take a few seconds", p_path.get_file()));
	if (import_mode == IMPORT_CHARACTER) {
		// copied into its own id-named folder, so deleting it later removes exactly this character's files
		const String destination = vformat("%s/%s/%s", CharacterCatalog::imported_directory(), CharacterCatalog::generate_uuid_v4(), sanitize_filename(p_path.get_file()));
		request_import_asset(p_path, destination, callable_mp(this, &CharacterEditor::import_character).bind(p_path, destination, p_done));
		return;
	}
	const String package_id = selected_package.is_valid() ? selected_package->get_package_id() : String();
	if (package_id.is_empty()) {
		status_label->set_text("No user animation package selected");
		import_finished(p_done);
		return;
	}
	const String destination = vformat("res://assets/models/imported_animations/%s/%s", package_id, sanitize_filename(p_path.get_file()));
	request_import_asset(p_path, destination, callable_mp(this, &CharacterEditor::import_animation).bind(destination, p_done));
}

void CharacterEditor::import_finished(const Callable &p_done) {
	import_in_progress = false;
	import_character_button->set_disabled(false);
	refresh_package_selection();
	if (p_done.is_valid()) {
		p_done.call();
	}
}

// Detects the skeleton's bone-name convention from its own bones and registers the character for this session.
void CharacterEditor::import_character(const Dictionary &p_result, const String &p_source, const String &p_destination, const Callable &p_done) {
	if (!(bool)p_result.get("ok", false)) {
		status_label->set_text(vformat("Import failed: %s", p_result.get("error", "unknown error")));
		import_finished(p_done);
		return;
	}
	const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(p_destination);
	if (scene.is_null()) {
		import_finished(p_done);
		ERR_FAIL_MSG(vformat("Imported character did not load: %s", p_destination));
	}
	Node *instance = scene->instantiate();
	Skeleton3D *found = Object::cast_to<Skeleton3D>(instance->find_child("Skeleton3D", true, false));
	const bool has_skeleton = found != nullptr && found->get_bone_count() > 0;
	const Variant prefix = has_skeleton ? HumanoidRetargeter::detect_bone_prefix(found) : Variant();
	bool has_skin = false;
	const TypedArray<Node> parts = instance->find_children("*", "MeshInstance3D", true, false);
	for (int64_t i = 0; i < parts.size(); i++) {
		MeshInstance3D *part = Object::cast_to<MeshInstance3D>((Object *)parts[i]);
		if (part->get_skin().is_valid() || !part->get_skeleton_path().is_empty()) {
			has_skin = true;
			break;
		}
	}
	Dictionary mapping = HumanoidRigMap::load_profile(p_destination);
	if (mapping.is_empty() && has_skeleton) {
		mapping = prefix.get_type() == Variant::NIL || String(prefix) == "B-" ? HumanoidRigMap::auto_map(found) : HumanoidRigMap::full_map_from_prefix(found, prefix);
	}
	memdelete(instance);
	const String kind = String("custom_") + p_destination.get_file().get_basename().to_snake_case();
	const String name = p_destination.get_file().get_basename();
	Dictionary info;
	info["id"] = p_destination.get_base_dir().get_file();
	info["kind_id"] = kind;
	info["model_path"] = p_destination;
	info["source_model_path"] = p_destination;
	info["display_name"] = name;
	info["bone_prefix"] = prefix;
	info["has_skin"] = has_skin;
	info["humanoid_map"] = mapping;
	custom_characters[kind] = info;
	persist_character(info, p_destination.get_basename() + String(".character.json"));
	int index = -1;
	for (int i = 0; i < character_picker->get_item_count(); i++) {
		if (String(character_picker->get_item_metadata(i)) == kind) {
			index = i;
			break;
		}
	}
	if (index < 0) {
		character_picker->add_item(name);
		index = character_picker->get_item_count() - 1;
		character_picker->set_item_metadata(index, kind);
	} else {
		character_picker->set_item_text(index, name);
	}
	String note;
	if (!has_skeleton) {
		note = " (unrigged - complete the Rig step)";
	} else if (!has_skin) {
		note = " (skeleton has no skinned mesh - complete the Rig step)";
	} else if (!rig_mapping_complete(mapping)) {
		note = " (humanoid mapping required)";
	}
	status_label->set_text(vformat("Imported %s%s", name, note));
	on_character_selected(index);
	import_finished(p_done);
}

// Retargets the file's clip onto the current character and keeps the source path in the selected package.
void CharacterEditor::import_animation(const Dictionary &p_result, const String &p_destination, const Callable &p_done) {
	if (!(bool)p_result.get("ok", false)) {
		status_label->set_text(vformat("Import failed: %s", p_result.get("error", "unknown error")));
		import_finished(p_done);
		return;
	}
	const Ref<Animation> retargeted = retarget_animation_source(p_destination);
	if (retargeted.is_null() || selected_package.is_null()) {
		import_finished(p_done);
		return;
	}
	const StringName clip = add_package_source(p_destination);
	custom_clips[clip] = retargeted;
	rebuild_custom_clip_library();
	const String package_name = selected_package->get_display_name();
	status_label->set_text(vformat("Imported %s into %s", p_destination.get_file(), package_name));
	populate_animation_controls();
	refresh_groups_and_select(package_name);
	select_animation_in_ui(clip);
	set_animation(clip);
	import_finished(p_done);
}

Ref<Animation> CharacterEditor::retarget_animation_source(const String &p_path) {
	const Ref<PackedScene> scene = ResourceLoader::get_singleton()->load(p_path);
	if (scene.is_null()) {
		status_label->set_text(vformat("Animation source is not an imported 3D scene: %s", p_path));
		return Ref<Animation>();
	}
	Node *instance = scene->instantiate();
	Skeleton3D *source = Object::cast_to<Skeleton3D>(instance->find_child("Skeleton3D", true, false));
	AnimationPlayer *player = Object::cast_to<AnimationPlayer>(instance->find_child("AnimationPlayer", true, false));
	if (source == nullptr || player == nullptr) {
		memdelete(instance);
		status_label->set_text(vformat("Import failed: %s has no Skeleton3D/AnimationPlayer", p_path.get_file()));
		return Ref<Animation>();
	}
	const Variant prefix = HumanoidRetargeter::detect_bone_prefix(source);
	const Ref<Animation> animation = UniversalAnimationPools::find_primary_animation(player);
	if (prefix.get_type() == Variant::NIL || animation.is_null()) {
		memdelete(instance);
		status_label->set_text(vformat("Import failed: unrecognized skeleton or no animation found in %s - ask your assistant to add support for this rig", p_path.get_file()));
		return Ref<Animation>();
	}
	const Ref<HumanoidBoneMapConfig> config = String(prefix).begins_with("B-") ? RetargetedMixamoAdapter::bone_map_config(current_bone_prefix())
																			   : UniversalAnimationPools::mixamo_family_bone_map_config(prefix, current_bone_prefix());
	const Ref<Animation> retargeted = HumanoidRetargeter::retarget_clip(source, animation, skeleton(), config, true);
	memdelete(instance);
	return retargeted;
}

void CharacterEditor::rebuild_custom_clip_library() {
	if (body.is_null()) {
		return;
	}
	AnimationPlayer *player = body->get_anim_player();
	if (player->is_playing()) {
		player->stop();
	}
	if (player->has_animation_library("custom")) {
		player->remove_animation_library("custom");
	}
	if (custom_clips.is_empty()) {
		return;
	}
	Ref<AnimationLibrary> library;
	library.instantiate();
	const Array clips = custom_clips.keys();
	for (int64_t i = 0; i < clips.size(); i++) {
		library->add_animation(clips[i], custom_clips[clips[i]]);
	}
	player->add_animation_library("custom", library);
}

// "" for the player (PlayerBodyAdapter gives its human the plain names), otherwise the loaded skeleton's own prefix.
String CharacterEditor::current_bone_prefix() const {
	if (character_kind == "player" || skeleton()->get_bone_count() == 0) {
		return "";
	}
	const Variant prefix = HumanoidRetargeter::detect_bone_prefix(skeleton());
	return prefix.get_type() == Variant::NIL ? String() : String(prefix);
}

String CharacterEditor::sanitize_filename(const String &p_name) {
	String clean = p_name;
	for (const char *bad : { "\"", ":", "?", "*", "<", ">", "|" }) {
		clean = clean.replace(bad, "_");
	}
	return clean;
}

String CharacterEditor::globalize_if_resource(const String &p_path) {
	if (p_path.begins_with("res://") || p_path.begins_with("user://")) {
		return ProjectSettings::get_singleton()->globalize_path(p_path);
	}
	return p_path;
}

// Only the editor process can run Godot's importer: ask it over the debugger channel and wait for its answer (15 s).
void CharacterEditor::request_import_asset(const String &p_source, const String &p_destination, const Callable &p_then) {
	if (!EngineDebugger::get_singleton()->is_active()) {
		Dictionary refused;
		refused["ok"] = false;
		refused["error"] = "Import requires running inside the editor (Play the scene from the Godot editor, not a standalone build)";
		p_then.call(refused);
		return;
	}
	pending_import_result = Dictionary();
	EngineDebugger::get_singleton()->send_message("mcp:import_asset_request", Array::make(p_source, p_destination));
	poll_import_reply(Time::get_singleton()->get_ticks_msec(), p_then);
}

void CharacterEditor::poll_import_reply(int64_t p_started, const Callable &p_then) {
	if (pending_import_result.is_empty() && (int64_t)Time::get_singleton()->get_ticks_msec() - p_started < 15000) {
		after_frames(1, callable_mp(this, &CharacterEditor::poll_import_reply).bind(p_started, p_then));
		return;
	}
	if (pending_import_result.is_empty()) {
		Dictionary timed_out;
		timed_out["ok"] = false;
		timed_out["error"] = "Timed out waiting for the editor to import the asset";
		p_then.call(timed_out);
		return;
	}
	p_then.call(pending_import_result);
}

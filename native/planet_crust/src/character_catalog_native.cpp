#include "character_catalog_native.h"

#include <godot_cpp/classes/crypto.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/core/class_db.hpp>

using namespace godot;

namespace {
const char *const GENERATED_DIRECTORY = "res://assets/models/generated_characters";
const char *const IMPORTED_DIRECTORY = "res://assets/models/imported_characters";
// Built-in characters keep their source models where they already lived before the catalog existed: their manifests are written alongside those files.
const char *const BUILTIN_DIRECTORIES[] = {
	"res://assets/models/pistol_starter/MotusMan",
	"res://assets/models/mixamo_characters",
	"res://assets/models/action_adventure_pack",
};
} // namespace

void CharacterCatalog::_bind_methods() {
	ClassDB::bind_static_method("CharacterCatalog", D_METHOD("generated_directory"), &CharacterCatalog::generated_directory);
	ClassDB::bind_static_method("CharacterCatalog", D_METHOD("imported_directory"), &CharacterCatalog::imported_directory);
	ClassDB::bind_static_method("CharacterCatalog", D_METHOD("generate_uuid_v4"), &CharacterCatalog::generate_uuid_v4);
	ClassDB::bind_static_method("CharacterCatalog", D_METHOD("ensure_id", "info"), &CharacterCatalog::ensure_id);
	ClassDB::bind_static_method("CharacterCatalog", D_METHOD("list_all"), &CharacterCatalog::list_all);
	ClassDB::bind_static_method("CharacterCatalog", D_METHOD("persist_character", "info", "manifest_path"), &CharacterCatalog::persist_character);
	ClassDB::bind_static_method("CharacterCatalog", D_METHOD("manifest_path_for_info", "info"), &CharacterCatalog::manifest_path_for_info);
	ClassDB::bind_static_method("CharacterCatalog", D_METHOD("generated_output_path", "character_id", "source_path"), &CharacterCatalog::generated_output_path);
	ClassDB::bind_static_method("CharacterCatalog", D_METHOD("remove_file", "path"), &CharacterCatalog::remove_file);
	ClassDB::bind_static_method("CharacterCatalog", D_METHOD("delete_character_assets", "path", "character_id"), &CharacterCatalog::delete_character_assets);
	ClassDB::bind_static_method("CharacterCatalog", D_METHOD("remove_directory_recursive", "absolute_path"), &CharacterCatalog::remove_directory_recursive);
	ClassDB::bind_static_method("CharacterCatalog", D_METHOD("delete_files_by_basename", "path"), &CharacterCatalog::delete_files_by_basename);
}

String CharacterCatalog::generated_directory() { return GENERATED_DIRECTORY; }
String CharacterCatalog::imported_directory() { return IMPORTED_DIRECTORY; }

// Every character (imported or generated) gets one of these at creation time, stored as its manifest's "id" field and used as its storage folder name:
// unlike a filename-derived kind_id, it can never collide with another character and never changes across renames or re-imports.
String CharacterCatalog::generate_uuid_v4() {
	Ref<Crypto> crypto;
	crypto.instantiate();
	PackedByteArray bytes = crypto->generate_random_bytes(16);
	bytes[6] = (bytes[6] & 0x0F) | 0x40;
	bytes[8] = (bytes[8] & 0x3F) | 0x80;
	const String hex = bytes.hex_encode();
	return vformat("%s-%s-%s-%s-%s", hex.substr(0, 8), hex.substr(8, 4), hex.substr(12, 4), hex.substr(16, 4), hex.substr(20, 12));
}

// Returns info's existing "id", assigning one first if it predates per-character ids (info is the live Dictionary the caller owns).
String CharacterCatalog::ensure_id(const Dictionary &p_info) {
	String character_id = p_info.get("id", "");
	if (character_id.is_empty()) {
		character_id = generate_uuid_v4();
		Dictionary info = p_info;
		info["id"] = character_id;
	}
	return character_id;
}

// Scans the imported, generated and built-in directories for ".character.json" manifests and returns kind_id -> info for every valid one found
// (skips anything whose model no longer resolves: a manifest left behind after its asset was deleted by hand).
Dictionary CharacterCatalog::list_all() {
	Dictionary found;
	_scan_directory(IMPORTED_DIRECTORY, found);
	_scan_directory(GENERATED_DIRECTORY, found);
	for (const char *directory : BUILTIN_DIRECTORIES) {
		_scan_directory(directory, found);
	}
	return found;
}

// Recurses so both the flat legacy layout (manifests directly under path) and per-character id folders (path/<uuid>/*) are found.
void CharacterCatalog::_scan_directory(const String &p_path, Dictionary &r_found) {
	Ref<DirAccess> directory = DirAccess::open(p_path);
	if (directory.is_null()) {
		return;
	}
	directory->list_dir_begin();
	String entry = directory->get_next();
	while (!entry.is_empty()) {
		const String entry_path = p_path.path_join(entry);
		if (directory->current_is_dir()) {
			_scan_directory(entry_path, r_found);
		} else if (entry.ends_with(".character.json")) {
			_read_manifest(entry_path, r_found);
		}
		entry = directory->get_next();
	}
	directory->list_dir_end();
}

void CharacterCatalog::_read_manifest(const String &p_manifest_path, Dictionary &r_found) {
	Ref<FileAccess> file = FileAccess::open(p_manifest_path, FileAccess::READ);
	if (file.is_null()) {
		return;
	}
	const Variant parsed = JSON::parse_string(file->get_as_text());
	if (parsed.get_type() != Variant::DICTIONARY) {
		return;
	}
	Dictionary info = parsed;
	const String kind_id = info.get("kind_id", "");
	const String model_path = info.get("model_path", "");
	if (kind_id.is_empty() || !ResourceLoader::get_singleton()->exists(model_path)) {
		return;
	}
	info["manifest_path"] = p_manifest_path;
	const bool had_id = !String(info.get("id", "")).is_empty();
	ensure_id(info);
	if (!had_id) {
		persist_character(info, p_manifest_path);
	}
	r_found[kind_id] = info;
}

// Writes info as manifest_path's JSON contents, removing any previous manifest location first if info is moving. False if the file could not be written.
bool CharacterCatalog::persist_character(const Dictionary &p_info, const String &p_manifest_path) {
	Dictionary info = p_info;
	const String old_manifest = info.get("manifest_path", "");
	if (!old_manifest.is_empty() && old_manifest != p_manifest_path) {
		remove_file(old_manifest);
	}
	info["manifest_path"] = p_manifest_path;
	Ref<FileAccess> file = FileAccess::open(p_manifest_path, FileAccess::WRITE);
	if (file.is_null()) {
		return false;
	}
	Dictionary persistent = info.duplicate(true);
	persistent["version"] = 1;
	file->store_string(JSON::stringify(persistent, "  "));
	return true;
}

String CharacterCatalog::manifest_path_for_info(const Dictionary &p_info) {
	const String model_path = p_info.get("model_path", "");
	return model_path.get_basename() + String(".character.json");
}

String CharacterCatalog::generated_output_path(const String &p_character_id, const String &p_source_path) {
	return vformat("%s/%s/%s_rigged.tscn", GENERATED_DIRECTORY, p_character_id, p_source_path.get_file().get_basename().to_snake_case());
}

void CharacterCatalog::remove_file(const String &p_path) {
	if (p_path.is_empty() || !FileAccess::file_exists(p_path)) {
		return;
	}
	DirAccess::remove_absolute(ProjectSettings::get_singleton()->globalize_path(p_path));
}

// Removes everything a character owns at one asset path: its own id folder outright, or (older characters sharing a flat directory) the basename sweep.
void CharacterCatalog::delete_character_assets(const String &p_path, const String &p_character_id) {
	if (p_path.is_empty()) {
		return;
	}
	const String directory = p_path.get_base_dir();
	if (!p_character_id.is_empty() && directory.get_file() == p_character_id) {
		remove_directory_recursive(ProjectSettings::get_singleton()->globalize_path(directory));
	} else {
		delete_files_by_basename(p_path);
	}
}

void CharacterCatalog::remove_directory_recursive(const String &p_absolute_path) {
	Ref<DirAccess> directory = DirAccess::open(p_absolute_path);
	if (directory.is_null()) {
		return;
	}
	directory->list_dir_begin();
	String entry = directory->get_next();
	while (!entry.is_empty()) {
		if (directory->current_is_dir()) {
			remove_directory_recursive(p_absolute_path.path_join(entry));
		} else {
			directory->remove(entry);
		}
		entry = directory->get_next();
	}
	directory->list_dir_end();
	DirAccess::remove_absolute(p_absolute_path);
}

// Imports and rig generation both leave a cluster of sibling files next to the primary asset (.import metadata, extracted textures
// "<basename>_<index>.<ext>"): "<basename>.*" and "<basename>_<digits>.*" only, never a bare prefix match.
void CharacterCatalog::delete_files_by_basename(const String &p_path) {
	if (p_path.is_empty()) {
		return;
	}
	const String directory = p_path.get_base_dir();
	const String basename = p_path.get_file().get_basename();
	Ref<DirAccess> dir_access = DirAccess::open(ProjectSettings::get_singleton()->globalize_path(directory));
	if (dir_access.is_null()) {
		return;
	}
	dir_access->list_dir_begin();
	String entry = dir_access->get_next();
	while (!entry.is_empty()) {
		if (!dir_access->current_is_dir() && _basename_owns_entry(entry, basename)) {
			dir_access->remove(entry);
		}
		entry = dir_access->get_next();
	}
	dir_access->list_dir_end();
}

bool CharacterCatalog::_basename_owns_entry(const String &p_entry, const String &p_basename) {
	if (!p_entry.begins_with(p_basename)) {
		return false;
	}
	const String remainder = p_entry.substr(p_basename.length());
	if (remainder.begins_with(".")) {
		return true;
	}
	if (!remainder.begins_with("_")) {
		return false;
	}
	const int dot_index = remainder.find(".");
	if (dot_index <= 1) {
		return false;
	}
	return remainder.substr(1, dot_index - 1).is_valid_int();
}

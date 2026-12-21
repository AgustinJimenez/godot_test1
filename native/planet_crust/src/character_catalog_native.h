#pragma once

// Native port of characters/character_catalog.gd: reads/writes the on-disk character catalog (the ".character.json" manifests the character editor tool's
// Import/Generate Rig features produce). Pure data layer: no UI side effects.

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace godot {

class CharacterCatalog : public RefCounted {
	GDCLASS(CharacterCatalog, RefCounted)

protected:
	static void _bind_methods();

public:
	static String generated_directory();
	static String imported_directory();
	static String generate_uuid_v4();
	static String ensure_id(const Dictionary &p_info);
	static Dictionary list_all();
	static bool persist_character(const Dictionary &p_info, const String &p_manifest_path);
	static String manifest_path_for_info(const Dictionary &p_info);
	static String generated_output_path(const String &p_character_id, const String &p_source_path);
	static void remove_file(const String &p_path);
	static void delete_character_assets(const String &p_path, const String &p_character_id);
	static void remove_directory_recursive(const String &p_absolute_path);
	static void delete_files_by_basename(const String &p_path);

private:
	static void _scan_directory(const String &p_path, Dictionary &r_found);
	static void _read_manifest(const String &p_manifest_path, Dictionary &r_found);
	static bool _basename_owns_entry(const String &p_entry, const String &p_basename);
};

} // namespace godot

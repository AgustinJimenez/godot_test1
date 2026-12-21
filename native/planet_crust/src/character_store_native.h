#pragma once

// Native ports of characters/hair_style_store.gd and characters/character_store.gd: saved hairstyles and saved characters (one JSON file each).

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>

namespace godot {

class HairStyleStore : public RefCounted {
	GDCLASS(HairStyleStore, RefCounted)

protected:
	static void _bind_methods();

public:
	static constexpr int VERSION = 1;

	// Letters, digits, space, - and _ only (no path characters), trimmed.
	static String clean_name(const String &p_style_name);
	static int save_style(const String &p_dir, const String &p_style_name, const Dictionary &p_style, const Dictionary &p_zones, double p_wet);
	static Dictionary load_style(const String &p_dir, const String &p_style_name);
	static PackedStringArray list_styles(const String &p_dir);
	static int delete_style(const String &p_dir, const String &p_style_name);
	static Dictionary _plain(const Dictionary &p_values);
	static Dictionary _named(const Dictionary &p_values);
};

class CharacterStore : public RefCounted {
	GDCLASS(CharacterStore, RefCounted)

protected:
	static void _bind_methods();

public:
	static constexpr int VERSION = 1;

	static int save_character(const String &p_dir, const String &p_character_name, const Dictionary &p_state);
	static Dictionary load_character(const String &p_dir, const String &p_character_name);
	static PackedStringArray list_characters(const String &p_dir);
	static int delete_character(const String &p_dir, const String &p_character_name);
	static Variant _plain(const Variant &p_value);
	static Variant _rich(const Variant &p_value);
	static Dictionary _named(const Dictionary &p_values);
};

} // namespace godot

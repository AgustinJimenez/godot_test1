#include "character_store_native.h"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/core/class_db.hpp>

using namespace godot;

namespace {
String json_path(const String &p_dir, const String &p_name) {
	return p_dir.path_join(HairStyleStore::clean_name(p_name) + String(".json"));
}

PackedStringArray list_json(const String &p_dir) {
	PackedStringArray names;
	if (!DirAccess::dir_exists_absolute(p_dir)) {
		return names;
	}
	const PackedStringArray files = DirAccess::get_files_at(p_dir);
	for (const String &file_name : files) {
		if (file_name.get_extension() == "json") {
			names.push_back(file_name.get_basename());
		}
	}
	names.sort();
	return names;
}

bool is_named_key(const String &p_key) {
	return p_key == "face_values" || p_key == "skin_values" || p_key == "hair_style";
}
} // namespace

// ---------------------------------------------------------------------------------------------------------
// HairStyleStore

void HairStyleStore::_bind_methods() {
	ClassDB::bind_static_method("HairStyleStore", D_METHOD("clean_name", "style_name"), &HairStyleStore::clean_name);
	ClassDB::bind_static_method("HairStyleStore", D_METHOD("save_style", "dir", "style_name", "style", "zones", "wet"), &HairStyleStore::save_style);
	ClassDB::bind_static_method("HairStyleStore", D_METHOD("load_style", "dir", "style_name"), &HairStyleStore::load_style);
	ClassDB::bind_static_method("HairStyleStore", D_METHOD("list_styles", "dir"), &HairStyleStore::list_styles);
	ClassDB::bind_static_method("HairStyleStore", D_METHOD("delete_style", "dir", "style_name"), &HairStyleStore::delete_style);
	BIND_CONSTANT(VERSION);
}

String HairStyleStore::clean_name(const String &p_style_name) {
	String out;
	for (int i = 0; i < p_style_name.length(); i++) {
		const char32_t c = p_style_name[i];
		const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
		if (c == ' ' || c == '-' || c == '_' || (c >= '0' && c <= '9') || letter) {
			out += String::chr(c);
		}
	}
	return out.strip_edges();
}

int HairStyleStore::save_style(const String &p_dir, const String &p_style_name, const Dictionary &p_style, const Dictionary &p_zones, double p_wet) {
	const String file_name = clean_name(p_style_name);
	if (file_name.is_empty()) {
		return ERR_INVALID_PARAMETER;
	}
	const Error made = DirAccess::make_dir_recursive_absolute(p_dir);
	if (made != OK && !DirAccess::dir_exists_absolute(p_dir)) {
		return made;
	}
	Dictionary zone_data;
	const Array zone_keys = p_zones.keys();
	for (int i = 0; i < zone_keys.size(); i++) {
		zone_data[String(zone_keys[i])] = _plain(p_zones[zone_keys[i]]);
	}
	Dictionary data;
	data["version"] = VERSION;
	data["style"] = _plain(p_style);
	data["zones"] = zone_data;
	data["wet"] = p_wet;
	Ref<FileAccess> file = FileAccess::open(p_dir.path_join(file_name + String(".json")), FileAccess::WRITE);
	if (file.is_null()) {
		return FileAccess::get_open_error();
	}
	file->store_string(JSON::stringify(data, "\t"));
	file->close();
	return OK;
}

// {"style": {StringName: value}, "zones": {String: {StringName: value}}, "wet": float}, or {} when there is no such style (or it is not readable).
Dictionary HairStyleStore::load_style(const String &p_dir, const String &p_style_name) {
	const String path = json_path(p_dir, p_style_name);
	if (!FileAccess::file_exists(path)) {
		return Dictionary();
	}
	const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(path));
	if (parsed.get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	const Dictionary data = parsed;
	Dictionary zones;
	const Variant raw_zones = data.get("zones", Dictionary());
	if (raw_zones.get_type() == Variant::DICTIONARY) {
		const Dictionary rz = raw_zones;
		const Array keys = rz.keys();
		for (int i = 0; i < keys.size(); i++) {
			if (Variant(rz[keys[i]]).get_type() == Variant::DICTIONARY) {
				zones[String(keys[i])] = _named(rz[keys[i]]);
			}
		}
	}
	const Variant raw_style = data.get("style", Dictionary());
	Dictionary result;
	result["style"] = raw_style.get_type() == Variant::DICTIONARY ? Variant(_named(raw_style)) : Variant(Dictionary());
	result["zones"] = zones;
	result["wet"] = (double)data.get("wet", 0.0);
	return result;
}

PackedStringArray HairStyleStore::list_styles(const String &p_dir) {
	return list_json(p_dir);
}

int HairStyleStore::delete_style(const String &p_dir, const String &p_style_name) {
	return DirAccess::remove_absolute(json_path(p_dir, p_style_name));
}

// {StringName: number} -> {String: number} (JSON keys are strings)
Dictionary HairStyleStore::_plain(const Dictionary &p_values) {
	Dictionary out;
	const Array keys = p_values.keys();
	for (int i = 0; i < keys.size(); i++) {
		const Variant value = p_values[keys[i]];
		const Variant::Type t = value.get_type();
		if (t == Variant::FLOAT || t == Variant::INT || t == Variant::BOOL) {
			out[String(keys[i])] = value;
		}
	}
	return out;
}

Dictionary HairStyleStore::_named(const Dictionary &p_values) {
	Dictionary out;
	const Array keys = p_values.keys();
	for (int i = 0; i < keys.size(); i++) {
		out[StringName(String(keys[i]))] = p_values[keys[i]];
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------
// CharacterStore: everything the editor sets (body, face and body shapes, skin, eyes, brows, hair, beard), one JSON file a character.
// Colors are stored as {"color": [r, g, b, a]}; Dictionary keys are stored as strings and come back as StringNames inside the dictionaries named in NAMED_KEYS.

void CharacterStore::_bind_methods() {
	ClassDB::bind_static_method("CharacterStore", D_METHOD("save_character", "dir", "character_name", "state"), &CharacterStore::save_character);
	ClassDB::bind_static_method("CharacterStore", D_METHOD("load_character", "dir", "character_name"), &CharacterStore::load_character);
	ClassDB::bind_static_method("CharacterStore", D_METHOD("list_characters", "dir"), &CharacterStore::list_characters);
	ClassDB::bind_static_method("CharacterStore", D_METHOD("delete_character", "dir", "character_name"), &CharacterStore::delete_character);
	BIND_CONSTANT(VERSION);
}

int CharacterStore::save_character(const String &p_dir, const String &p_character_name, const Dictionary &p_state) {
	const String file_name = HairStyleStore::clean_name(p_character_name);
	if (file_name.is_empty()) {
		return ERR_INVALID_PARAMETER;
	}
	const Error made = DirAccess::make_dir_recursive_absolute(p_dir);
	if (made != OK && !DirAccess::dir_exists_absolute(p_dir)) {
		return made;
	}
	Ref<FileAccess> file = FileAccess::open(p_dir.path_join(file_name + String(".json")), FileAccess::WRITE);
	if (file.is_null()) {
		return FileAccess::get_open_error();
	}
	Dictionary data;
	data["version"] = VERSION;
	data["state"] = _plain(p_state);
	file->store_string(JSON::stringify(data, "\t"));
	file->close();
	return OK;
}

// The saved state (keys as the lab keeps them), or {} when there is no such character (or it is not readable).
Dictionary CharacterStore::load_character(const String &p_dir, const String &p_character_name) {
	const String path = json_path(p_dir, p_character_name);
	if (!FileAccess::file_exists(path)) {
		return Dictionary();
	}
	const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(path));
	if (parsed.get_type() != Variant::DICTIONARY || Variant(Dictionary(parsed).get("state", Variant())).get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	const Dictionary raw = Dictionary(parsed)["state"];
	Dictionary state;
	const Array keys = raw.keys();
	for (int i = 0; i < keys.size(); i++) {
		Variant value = _rich(raw[keys[i]]);
		const String key = String(keys[i]);
		if (is_named_key(key) && value.get_type() == Variant::DICTIONARY) {
			value = _named(value);
		} else if (key == "hair_zones" && value.get_type() == Variant::DICTIONARY) {
			Dictionary zones;
			const Dictionary vd = value;
			const Array zone_keys = vd.keys();
			for (int z = 0; z < zone_keys.size(); z++) {
				if (Variant(vd[zone_keys[z]]).get_type() == Variant::DICTIONARY) {
					zones[String(zone_keys[z])] = _named(vd[zone_keys[z]]);
				}
			}
			value = zones;
		}
		state[key] = value;
	}
	return state;
}

PackedStringArray CharacterStore::list_characters(const String &p_dir) {
	return list_json(p_dir);
}

int CharacterStore::delete_character(const String &p_dir, const String &p_character_name) {
	return DirAccess::remove_absolute(json_path(p_dir, p_character_name));
}

// Variant -> JSON-safe (Colors as {"color": [...]}, Vector2/3 as {"vec": [...]}, keys as strings)
Variant CharacterStore::_plain(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::COLOR: {
			const Color c = p_value;
			Array channels;
			channels.push_back(c.r);
			channels.push_back(c.g);
			channels.push_back(c.b);
			channels.push_back(c.a);
			Dictionary d;
			d["color"] = channels;
			return d;
		}
		case Variant::VECTOR2: {
			const Vector2 v = p_value;
			Array parts;
			parts.push_back(v.x);
			parts.push_back(v.y);
			Dictionary d;
			d["vec"] = parts;
			return d;
		}
		case Variant::VECTOR3: {
			const Vector3 v = p_value;
			Array parts;
			parts.push_back(v.x);
			parts.push_back(v.y);
			parts.push_back(v.z);
			Dictionary d;
			d["vec"] = parts;
			return d;
		}
		case Variant::DICTIONARY: {
			const Dictionary source = p_value;
			Dictionary out;
			const Array keys = source.keys();
			for (int i = 0; i < keys.size(); i++) {
				out[String(keys[i])] = _plain(source[keys[i]]);
			}
			return out;
		}
		case Variant::ARRAY: {
			const Array source = p_value;
			Array out;
			for (int i = 0; i < source.size(); i++) {
				out.push_back(_plain(source[i]));
			}
			return out;
		}
		case Variant::STRING_NAME:
			return String(p_value);
		default:
			return p_value;
	}
}

Variant CharacterStore::_rich(const Variant &p_value) {
	if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary d = p_value;
		if (d.size() == 1 && d.has("color") && Variant(d["color"]).get_type() == Variant::ARRAY && Array(d["color"]).size() == 4) {
			const Array c = d["color"];
			return Color((float)(double)c[0], (float)(double)c[1], (float)(double)c[2], (float)(double)c[3]);
		}
		if (d.size() == 1 && d.has("vec") && Variant(d["vec"]).get_type() == Variant::ARRAY) {
			const Array v = d["vec"];
			if (v.size() == 2) {
				return Vector2((float)(double)v[0], (float)(double)v[1]);
			}
			return Vector3((float)(double)v[0], (float)(double)v[1], (float)(double)v[2]);
		}
		Dictionary out;
		const Array keys = d.keys();
		for (int i = 0; i < keys.size(); i++) {
			out[keys[i]] = _rich(d[keys[i]]);
		}
		return out;
	}
	if (p_value.get_type() == Variant::ARRAY) {
		const Array source = p_value;
		Array out;
		for (int i = 0; i < source.size(); i++) {
			out.push_back(_rich(source[i]));
		}
		return out;
	}
	return p_value;
}

Dictionary CharacterStore::_named(const Dictionary &p_values) {
	Dictionary out;
	const Array keys = p_values.keys();
	for (int i = 0; i < keys.size(); i++) {
		out[StringName(String(keys[i]))] = p_values[keys[i]];
	}
	return out;
}

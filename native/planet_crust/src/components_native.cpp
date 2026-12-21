#include "components_native.h"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/multi_mesh.hpp>
#include <godot_cpp/classes/multi_mesh_instance3d.hpp>
#include <godot_cpp/classes/navigation_mesh.hpp>
#include <godot_cpp/classes/property_tweener.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/scene_tree_timer.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/spot_light3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <vector>

#include "hud_native.h"
#include "player_body_native.h"
#include "player_native.h"

using namespace godot;

namespace {
double flicker_energy(double p_base, double p_amount, double p_speed, double p_phase) {
	const double t = (Time::get_singleton()->get_ticks_msec() / 1000.0) * p_speed + p_phase;
	const double n = Math::sin(t) * 0.5 + Math::sin(t * 2.7) * 0.3 + Math::sin(t * 5.3) * 0.2;
	return Math::max(0.0, p_base + n * p_amount);
}

Hud *find_hud(SceneTree *p_tree) {
	return p_tree != nullptr ? Object::cast_to<Hud>(p_tree->get_first_node_in_group("hud")) : nullptr;
}
} // namespace

// ---------------------------------------------------------------------------------------------------------
// FlickerOmniLight / FlickerSpotLight

#define FLICKER_BIND(CLASS)                                                                                                 \
	ClassDB::bind_method(D_METHOD("get_base_energy"), &CLASS::get_base_energy);                                             \
	ClassDB::bind_method(D_METHOD("set_base_energy", "value"), &CLASS::set_base_energy);                                    \
	ClassDB::bind_method(D_METHOD("get_flicker_amount"), &CLASS::get_flicker_amount);                                       \
	ClassDB::bind_method(D_METHOD("set_flicker_amount", "value"), &CLASS::set_flicker_amount);                              \
	ClassDB::bind_method(D_METHOD("get_flicker_speed"), &CLASS::get_flicker_speed);                                         \
	ClassDB::bind_method(D_METHOD("set_flicker_speed", "value"), &CLASS::set_flicker_speed);                                \
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "base_energy"), "set_base_energy", "get_base_energy");                        \
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "flicker_amount"), "set_flicker_amount", "get_flicker_amount");               \
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "flicker_speed"), "set_flicker_speed", "get_flicker_speed");

void FlickerOmniLight::_bind_methods() {
	FLICKER_BIND(FlickerOmniLight)
}

FlickerOmniLight::FlickerOmniLight() {
	phase_offset = UtilityFunctions::randf() * 1000.0;
}

void FlickerOmniLight::_process(double) {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	set_param(Light3D::PARAM_ENERGY, flicker_energy(base_energy, flicker_amount, flicker_speed, phase_offset));
}

void FlickerSpotLight::_bind_methods() {
	FLICKER_BIND(FlickerSpotLight)
}

FlickerSpotLight::FlickerSpotLight() {
	phase_offset = UtilityFunctions::randf() * 1000.0;
}

void FlickerSpotLight::_process(double) {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	set_param(Light3D::PARAM_ENERGY, flicker_energy(base_energy, flicker_amount, flicker_speed, phase_offset));
}

// ---------------------------------------------------------------------------------------------------------
// Note

void Note::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_text"), &Note::get_text);
	ClassDB::bind_method(D_METHOD("set_text", "value"), &Note::set_text);
	ClassDB::bind_method(D_METHOD("_on_interactable_interacted", "player"), &Note::_on_interactable_interacted);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "text", PROPERTY_HINT_MULTILINE_TEXT), "set_text", "get_text");
}

void Note::_on_interactable_interacted(Node3D *) {
	if (Hud *hud = find_hud(get_tree())) {
		hud->show_note(text);
	}
}

// ---------------------------------------------------------------------------------------------------------
// ItemCatalog / ObjectDefinition / ObjectCatalog

void ItemCatalog::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_items"), &ItemCatalog::get_items);
	ClassDB::bind_method(D_METHOD("set_items", "value"), &ItemCatalog::set_items);
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "items", PROPERTY_HINT_TYPE_STRING, String::num_int64(Variant::OBJECT) + "/" + String::num_int64(PROPERTY_HINT_RESOURCE_TYPE) + ":Resource"), "set_items", "get_items");
}

void ObjectDefinition::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_id"), &ObjectDefinition::get_id);
	ClassDB::bind_method(D_METHOD("set_id", "value"), &ObjectDefinition::set_id);
	ClassDB::bind_method(D_METHOD("get_display_name"), &ObjectDefinition::get_display_name);
	ClassDB::bind_method(D_METHOD("set_display_name", "value"), &ObjectDefinition::set_display_name);
	ClassDB::bind_method(D_METHOD("get_category"), &ObjectDefinition::get_category);
	ClassDB::bind_method(D_METHOD("set_category", "value"), &ObjectDefinition::set_category);
	ClassDB::bind_method(D_METHOD("get_tags"), &ObjectDefinition::get_tags);
	ClassDB::bind_method(D_METHOD("set_tags", "value"), &ObjectDefinition::set_tags);
	ClassDB::bind_method(D_METHOD("get_scene"), &ObjectDefinition::get_scene);
	ClassDB::bind_method(D_METHOD("set_scene", "value"), &ObjectDefinition::set_scene);
	ClassDB::bind_method(D_METHOD("get_preview_scale"), &ObjectDefinition::get_preview_scale);
	ClassDB::bind_method(D_METHOD("set_preview_scale", "value"), &ObjectDefinition::set_preview_scale);
	ClassDB::bind_method(D_METHOD("get_preview_rotation_degrees"), &ObjectDefinition::get_preview_rotation_degrees);
	ClassDB::bind_method(D_METHOD("set_preview_rotation_degrees", "value"), &ObjectDefinition::set_preview_rotation_degrees);
	ClassDB::bind_method(D_METHOD("get_preview_offset"), &ObjectDefinition::get_preview_offset);
	ClassDB::bind_method(D_METHOD("set_preview_offset", "value"), &ObjectDefinition::set_preview_offset);
	ClassDB::bind_method(D_METHOD("matches", "query", "category_filter"), &ObjectDefinition::matches, DEFVAL(StringName()));
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "id"), "set_id", "get_id");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "display_name"), "set_display_name", "get_display_name");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "category"), "set_category", "get_category");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "tags"), "set_tags", "get_tags");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "scene", PROPERTY_HINT_RESOURCE_TYPE, "PackedScene"), "set_scene", "get_scene");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "preview_scale"), "set_preview_scale", "get_preview_scale");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "preview_rotation_degrees"), "set_preview_rotation_degrees", "get_preview_rotation_degrees");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "preview_offset"), "set_preview_offset", "get_preview_offset");
}

bool ObjectDefinition::matches(const String &p_query, const StringName &p_category_filter) const {
	if (p_category_filter != StringName() && category != p_category_filter) {
		return false;
	}
	const String normalized = p_query.strip_edges().to_lower();
	if (normalized.is_empty()) {
		return true;
	}
	if (display_name.to_lower().contains(normalized) || String(id).to_lower().contains(normalized)) {
		return true;
	}
	for (const String &tag : tags) {
		if (tag.to_lower().contains(normalized)) {
			return true;
		}
	}
	return false;
}

void ObjectCatalog::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_id"), &ObjectCatalog::get_id);
	ClassDB::bind_method(D_METHOD("set_id", "value"), &ObjectCatalog::set_id);
	ClassDB::bind_method(D_METHOD("get_display_name"), &ObjectCatalog::get_display_name);
	ClassDB::bind_method(D_METHOD("set_display_name", "value"), &ObjectCatalog::set_display_name);
	ClassDB::bind_method(D_METHOD("get_entries"), &ObjectCatalog::get_entries);
	ClassDB::bind_method(D_METHOD("set_entries", "value"), &ObjectCatalog::set_entries);
	ClassDB::bind_method(D_METHOD("categories"), &ObjectCatalog::categories);
	ClassDB::bind_method(D_METHOD("filtered", "query", "category_filter"), &ObjectCatalog::filtered, DEFVAL(String()), DEFVAL(StringName()));
	ClassDB::bind_method(D_METHOD("find_by_id", "object_id"), &ObjectCatalog::find_by_id);
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "id"), "set_id", "get_id");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "display_name"), "set_display_name", "get_display_name");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "entries", PROPERTY_HINT_TYPE_STRING, String::num_int64(Variant::OBJECT) + "/" + String::num_int64(PROPERTY_HINT_RESOURCE_TYPE) + ":ObjectDefinition"), "set_entries", "get_entries");
}

PackedStringArray ObjectCatalog::categories() const {
	Dictionary unique;
	for (int i = 0; i < entries.size(); i++) {
		Ref<ObjectDefinition> entry = entries[i];
		if (entry.is_valid() && entry->get_category() != StringName()) {
			unique[entry->get_category()] = true;
		}
	}
	PackedStringArray result;
	const Array keys = unique.keys();
	for (int i = 0; i < keys.size(); i++) {
		result.push_back(String(keys[i]));
	}
	result.sort();
	return result;
}

TypedArray<ObjectDefinition> ObjectCatalog::filtered(const String &p_query, const StringName &p_category_filter) const {
	TypedArray<ObjectDefinition> result;
	for (int i = 0; i < entries.size(); i++) {
		Ref<ObjectDefinition> entry = entries[i];
		if (entry.is_valid() && entry->matches(p_query, p_category_filter)) {
			result.push_back(entry);
		}
	}
	return result;
}

Ref<ObjectDefinition> ObjectCatalog::find_by_id(const StringName &p_object_id) const {
	for (int i = 0; i < entries.size(); i++) {
		Ref<ObjectDefinition> entry = entries[i];
		if (entry.is_valid() && entry->get_id() == p_object_id) {
			return entry;
		}
	}
	return Ref<ObjectDefinition>();
}

// ---------------------------------------------------------------------------------------------------------
// DamageHitEffect

void DamageHitEffect::_bind_methods() {
	ClassDB::bind_static_method("DamageHitEffect", D_METHOD("spawn", "parent", "hit_position", "hit_normal"), &DamageHitEffect::spawn);
	ClassDB::bind_method(D_METHOD("_emit_burst", "hit_normal"), &DamageHitEffect::_emit_burst);
}

void DamageHitEffect::spawn(Node *p_parent, const Vector3 &p_hit_position, const Vector3 &p_hit_normal) {
	if (p_parent == nullptr) {
		return;
	}
	DamageHitEffect *effect = memnew(DamageHitEffect);
	p_parent->add_child(effect);
	effect->set_global_position(p_hit_position + p_hit_normal * 0.015f);
	effect->_emit_burst(p_hit_normal);
}

void DamageHitEffect::_emit_burst(const Vector3 &p_hit_normal) {
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_albedo(Color(0.72f, 0.015f, 0.02f));
	material->set_feature(BaseMaterial3D::FEATURE_EMISSION, true);
	material->set_emission(Color(0.55f, 0.005f, 0.008f));
	material->set_emission_energy_multiplier(1.8f);
	Ref<SphereMesh> particle_mesh;
	particle_mesh.instantiate();
	particle_mesh->set_radius(PARTICLE_RADIUS);
	particle_mesh->set_height(PARTICLE_RADIUS * 2.0);
	particle_mesh->set_material(material);
	Vector3 outward = p_hit_normal.normalized();
	if (outward.length_squared() < 0.001f) {
		outward = Vector3(0, 1, 0);
	}
	Vector3 tangent = outward.cross(Vector3(0, 1, 0));
	if (tangent.length_squared() < 0.001f) {
		tangent = outward.cross(Vector3(1, 0, 0));
	}
	tangent = tangent.normalized();
	const Vector3 bitangent = outward.cross(tangent).normalized();
	Ref<Tween> tween = create_tween();
	tween->set_parallel();
	for (int index = 0; index < PARTICLE_COUNT; index++) {
		MeshInstance3D *particle = memnew(MeshInstance3D);
		particle->set_mesh(particle_mesh);
		particle->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		add_child(particle);
		const double angle = Math_TAU * (double)index / (double)PARTICLE_COUNT;
		const Vector3 spread = tangent * (float)Math::cos(angle) + bitangent * (float)Math::sin(angle);
		const Vector3 direction = (outward * 0.55f + spread * 0.85f).normalized();
		const double distance = 0.12 + 0.05 * (double)(index % 3);
		tween->tween_property(particle, "position", direction * (float)distance, BURST_DURATION)->set_trans(Tween::TRANS_QUAD)->set_ease(Tween::EASE_OUT);
		tween->tween_property(particle, "scale", Vector3(), BURST_DURATION)->set_trans(Tween::TRANS_QUAD)->set_ease(Tween::EASE_IN);
	}
	tween->connect("finished", Callable(this, "queue_free"));
}

// ---------------------------------------------------------------------------------------------------------
// Door

void Door::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_open_angle_deg"), &Door::get_open_angle_deg);
	ClassDB::bind_method(D_METHOD("set_open_angle_deg", "value"), &Door::set_open_angle_deg);
	ClassDB::bind_method(D_METHOD("get_swing_time"), &Door::get_swing_time);
	ClassDB::bind_method(D_METHOD("set_swing_time", "value"), &Door::set_swing_time);
	ClassDB::bind_method(D_METHOD("get_locked"), &Door::get_locked);
	ClassDB::bind_method(D_METHOD("set_locked", "value"), &Door::set_locked);
	ClassDB::bind_method(D_METHOD("get_required_item"), &Door::get_required_item);
	ClassDB::bind_method(D_METHOD("set_required_item", "value"), &Door::set_required_item);
	ClassDB::bind_method(D_METHOD("_on_interactable_interacted", "player"), &Door::_on_interactable_interacted);
	ClassDB::bind_method(D_METHOD("_on_swing_done"), &Door::_on_swing_done);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "open_angle_deg"), "set_open_angle_deg", "get_open_angle_deg");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "swing_time"), "set_swing_time", "get_swing_time");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "locked"), "set_locked", "get_locked");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "required_item", PROPERTY_HINT_RESOURCE_TYPE, "Item"), "set_required_item", "get_required_item");
}

void Door::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	interactable = Object::cast_to<Interactable>(get_node_or_null(NodePath("Body/Interactable")));
}

void Door::_on_swing_done() {
	busy = false;
}

void Door::_on_interactable_interacted(Node3D *p_player) {
	if (busy) {
		return;
	}
	Hud *hud = find_hud(get_tree());
	if (locked) {
		Inventory *inventory = p_player != nullptr ? Object::cast_to<Inventory>(p_player->get_node_or_null(NodePath("Inventory"))) : nullptr;
		if (required_item.is_valid() && inventory != nullptr && inventory->count_of(required_item) > 0) {
			inventory->remove_item(required_item, 1);
			locked = false;
			if (hud != nullptr) {
				hud->toast(String("Unlocked with ") + required_item->get_display_name());
			}
		} else {
			if (hud != nullptr) {
				const String need = required_item.is_valid() ? required_item->get_display_name() : String("a key");
				hud->toast(String("Locked — needs ") + need);
			}
			return;
		}
	}
	busy = true;
	open = !open;
	if (interactable != nullptr) {
		interactable->set_prompt(open ? "Close door" : "Open door");
	}
	const double target_y = open ? Math::deg_to_rad(open_angle_deg) : 0.0;
	Ref<Tween> tween = create_tween();
	tween->set_trans(Tween::TRANS_SINE)->set_ease(Tween::EASE_IN_OUT);
	tween->tween_property(this, "rotation:y", target_y, swing_time);
	tween->connect("finished", Callable(this, "_on_swing_done"));
}

// ---------------------------------------------------------------------------------------------------------
// TargetDummy

void TargetDummy::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_on_damaged", "amount"), &TargetDummy::_on_damaged);
	ClassDB::bind_method(D_METHOD("_on_died"), &TargetDummy::_on_died);
}

void TargetDummy::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	health = Object::cast_to<Health>(get_node_or_null(NodePath("Health")));
	// One shared material instance per dummy so the hit flash (emission pulse) affects the whole figure without touching other dummies.
	mat.instantiate();
	mat->set_albedo(Color(0.72f, 0.7f, 0.63f));
	mat->set_roughness(0.9f);
	mat->set_feature(BaseMaterial3D::FEATURE_EMISSION, true);
	mat->set_emission(Color(1, 0.2f, 0.15f));
	mat->set_emission_energy_multiplier(0.0f);
	if (Node *visual = get_node_or_null(NodePath("Visual"))) {
		for (int i = 0; i < visual->get_child_count(); i++) {
			if (MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(visual->get_child(i))) {
				mesh->set_material_override(mat);
			}
		}
	}
	if (health != nullptr) {
		health->connect("damaged", Callable(this, "_on_damaged"));
		health->connect("died", Callable(this, "_on_died"));
	}
}

void TargetDummy::_on_damaged(double) {
	if (flash_tween.is_valid()) {
		flash_tween->kill();
	}
	mat->set_emission_energy_multiplier(1.4f);
	flash_tween = create_tween();
	flash_tween->tween_property(mat.ptr(), "emission_energy_multiplier", 0.0, 0.25);
}

void TargetDummy::_on_died() {
	set_collision_layer(0); // stop eating bullets once down
	mat->set_albedo(Color(0.35f, 0.33f, 0.3f));
	Ref<Tween> tween = create_tween();
	tween->tween_property(this, "rotation:x", get_rotation().x + Math_TAU / 4.0, 0.7)->set_trans(Tween::TRANS_QUAD)->set_ease(Tween::EASE_IN);
}

// ---------------------------------------------------------------------------------------------------------
// AnimationStation

void AnimationStation::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_display_name"), &AnimationStation::get_display_name);
	ClassDB::bind_method(D_METHOD("set_display_name", "value"), &AnimationStation::set_display_name);
	ClassDB::bind_method(D_METHOD("get_animation_name"), &AnimationStation::get_animation_name);
	ClassDB::bind_method(D_METHOD("set_animation_name", "value"), &AnimationStation::set_animation_name);
	ClassDB::bind_method(D_METHOD("get_animation_speed"), &AnimationStation::get_animation_speed);
	ClassDB::bind_method(D_METHOD("set_animation_speed", "value"), &AnimationStation::set_animation_speed);
	ClassDB::bind_method(D_METHOD("get_enable_torch"), &AnimationStation::get_enable_torch);
	ClassDB::bind_method(D_METHOD("set_enable_torch", "value"), &AnimationStation::set_enable_torch);
	ClassDB::bind_method(D_METHOD("_on_interactable_interacted", "player"), &AnimationStation::_on_interactable_interacted);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "display_name"), "set_display_name", "get_display_name");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "animation_name"), "set_animation_name", "get_animation_name");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "animation_speed"), "set_animation_speed", "get_animation_speed");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enable_torch"), "set_enable_torch", "get_enable_torch");
}

void AnimationStation::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	label = Object::cast_to<Label3D>(get_node_or_null(NodePath("Label")));
	interactable = Object::cast_to<Interactable>(get_node_or_null(NodePath("Interactable")));
	if (label != nullptr) {
		label->set_text(String("PRESS [E]  ") + display_name);
	}
	if (interactable != nullptr) {
		interactable->set_prompt(String("Preview ") + display_name);
	}
}

void AnimationStation::_on_interactable_interacted(Node3D *p_player) {
	Player *player = Object::cast_to<Player>(p_player);
	if (player == nullptr) {
		return;
	}
	if (enable_torch) {
		if (SpotLight3D *flashlight = Object::cast_to<SpotLight3D>(player->get("flashlight"))) {
			flashlight->set_visible(true);
		}
	} else if (animation_name != StringName()) {
		if (PlayerBody *body = Object::cast_to<PlayerBody>(player->get("body"))) {
			body->play_action_animation(animation_name, animation_speed);
		}
	}
	if (Hud *hud = find_hud(get_tree())) {
		hud->toast(display_name);
	}
}

// ---------------------------------------------------------------------------------------------------------
// NavBake

void NavBake::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_source_paths"), &NavBake::get_source_paths);
	ClassDB::bind_method(D_METHOD("set_source_paths", "value"), &NavBake::set_source_paths);
	ClassDB::bind_method(D_METHOD("_bake"), &NavBake::_bake);
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "source_paths", PROPERTY_HINT_TYPE_STRING, String::num_int64(Variant::NODE_PATH) + ":"), "set_source_paths", "get_source_paths");
}

NavBake::NavBake() {
	source_paths.push_back(NodePath("Geometry"));
}

void NavBake::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	for (int i = 0; i < source_paths.size(); i++) {
		Node *source = get_parent() != nullptr ? get_parent()->get_node_or_null(NodePath(source_paths[i])) : nullptr;
		if (source != nullptr) {
			source->add_to_group("navmesh_source");
		}
	}
	// Give CSG shapes time to build their deferred collision bodies before the parser reads them: the deferred work is wall-clock/load bound, not tied to
	// the physics tick rate, so a real-time wait is what actually needs to elapse.
	get_tree()->create_timer(0.5)->connect("timeout", Callable(this, "_bake"));
}

void NavBake::_bake() {
	bake_navigation_mesh(false);
}

// ---------------------------------------------------------------------------------------------------------
// TitleScreen

void TitleScreen::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_on_new_game_pressed"), &TitleScreen::_on_new_game_pressed);
	ClassDB::bind_method(D_METHOD("_on_quit_pressed"), &TitleScreen::_on_quit_pressed);
}

void TitleScreen::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	Button *new_game = Object::cast_to<Button>(get_node_or_null(NodePath("Panel/Margin/VBox/NewGameButton")));
	Button *quit = Object::cast_to<Button>(get_node_or_null(NodePath("Panel/Margin/VBox/QuitButton")));
	if (new_game != nullptr) {
		new_game->connect("pressed", Callable(this, "_on_new_game_pressed"));
	}
	if (quit != nullptr) {
		quit->connect("pressed", Callable(this, "_on_quit_pressed"));
	}
}

void TitleScreen::_on_new_game_pressed() {
	// The parametric human editor: New Game > editor > "Save and continue" > the planet lab (task 106)
	Engine::get_singleton()->set_meta("character_editor_flow", true);
	get_tree()->change_scene_to_file("res://tests/manual/humans/human_body_lab.tscn");
}

void TitleScreen::_on_quit_pressed() {
	get_tree()->quit();
}

// ---------------------------------------------------------------------------------------------------------
// CeilingTileGrid

void CeilingTileGrid::_bind_methods() {
#define CTG_PROP(NAME, TYPE)                                                              \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &CeilingTileGrid::get_##NAME);           \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &CeilingTileGrid::set_##NAME);  \
	ADD_PROPERTY(PropertyInfo(TYPE, #NAME), "set_" #NAME, "get_" #NAME);
	CTG_PROP(width, Variant::FLOAT)
	CTG_PROP(depth, Variant::FLOAT)
	CTG_PROP(tile_size, Variant::FLOAT)
	CTG_PROP(tile_size_z, Variant::FLOAT)
	CTG_PROP(tile_gap, Variant::FLOAT)
	CTG_PROP(tile_thickness, Variant::FLOAT)
	CTG_PROP(backing_thickness, Variant::FLOAT)
#undef CTG_PROP
	ClassDB::bind_method(D_METHOD("get_tile_material"), &CeilingTileGrid::get_tile_material);
	ClassDB::bind_method(D_METHOD("set_tile_material", "value"), &CeilingTileGrid::set_tile_material);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "tile_material", PROPERTY_HINT_RESOURCE_TYPE, "Material"), "set_tile_material", "get_tile_material");
	ClassDB::bind_method(D_METHOD("get_grid_material"), &CeilingTileGrid::get_grid_material);
	ClassDB::bind_method(D_METHOD("set_grid_material", "value"), &CeilingTileGrid::set_grid_material);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "grid_material", PROPERTY_HINT_RESOURCE_TYPE, "Material"), "set_grid_material", "get_grid_material");
}

void CeilingTileGrid::_ready() {
	_build_backing();
	_build_tiles();
}

void CeilingTileGrid::_build_backing() {
	MeshInstance3D *mesh_instance = memnew(MeshInstance3D);
	Ref<BoxMesh> box;
	box.instantiate();
	box->set_size(Vector3(width, backing_thickness, depth));
	mesh_instance->set_mesh(box);
	mesh_instance->set_material_override(grid_material);
	mesh_instance->set_position(Vector3(0.0f, -backing_thickness * 0.5, 0.0f));
	add_child(mesh_instance);
}

void CeilingTileGrid::_build_tiles() {
	const double size_z = tile_size_z > 0.0 ? tile_size_z : tile_size;
	Ref<BoxMesh> box;
	box.instantiate();
	box->set_size(Vector3(tile_size - tile_gap, tile_thickness, size_z - tile_gap));
	const int cols = (int)Math::round(width / tile_size);
	const int rows = (int)Math::round(depth / size_z);
	Ref<MultiMesh> multimesh;
	multimesh.instantiate();
	multimesh->set_transform_format(MultiMesh::TRANSFORM_3D);
	multimesh->set_mesh(box);
	multimesh->set_instance_count(cols * rows);
	const double start_x = -width * 0.5 + tile_size * 0.5;
	const double start_z = -depth * 0.5 + size_z * 0.5;
	const double y = -backing_thickness - tile_thickness * 0.5;
	int index = 0;
	for (int row = 0; row < rows; row++) {
		for (int col = 0; col < cols; col++) {
			const double x = start_x + col * tile_size;
			const double z = start_z + row * size_z;
			multimesh->set_instance_transform(index, Transform3D(Basis(), Vector3(x, y, z)));
			index++;
		}
	}
	MultiMeshInstance3D *mmi = memnew(MultiMeshInstance3D);
	mmi->set_multimesh(multimesh);
	mmi->set_material_override(tile_material);
	add_child(mmi);
}

// ---------------------------------------------------------------------------------------------------------
// DebugMirror

void DebugMirror::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_on_player_character_changed", "body"), &DebugMirror::_on_player_character_changed);
}

void DebugMirror::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	mirror_z = get_global_position().z;
}

void DebugMirror::_process(double) {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	Node *player = get_tree()->get_first_node_in_group("player");
	PlayerBody *mirror_body = Object::cast_to<PlayerBody>(get_node_or_null(NodePath("MirrorBody")));
	if (player == nullptr || mirror_body == nullptr) {
		return;
	}
	PlayerBody *body = Object::cast_to<PlayerBody>(player->get("body"));
	if (body == nullptr) {
		return;
	}
	if (!character_signal_connected) {
		body->connect("character_changed", Callable(this, "_on_player_character_changed").bind(body));
		character_signal_connected = true;
	}
	const Transform3D src = body->get_global_transform();
	// Mirror the position across the glass, and turn the double to face back out at the viewer (reflected_yaw = PI - yaw). We deliberately don't true-mirror
	// the whole basis (that needs a negative-determinant transform): on a skinned mesh that flips triangle winding and breaks backface culling/normals.
	const double yaw = src.basis.get_euler().y;
	mirror_body->set_global_transform(Transform3D(Basis(Vector3(0, 1, 0), Math_PI - yaw), Vector3(src.origin.x, src.origin.y, 2.0 * mirror_z - src.origin.z)));
	mirror_body->set("head_pitch", body->get("head_pitch"));
	mirror_body->set("head_yaw", body->get("head_yaw"));
	// Copy the real body's animation state 1:1 so the double never drifts out of sync with what the player is actually doing.
	AnimationPlayer *src_anim = Object::cast_to<AnimationPlayer>(body->get("anim_player"));
	AnimationPlayer *dst_anim = Object::cast_to<AnimationPlayer>(mirror_body->get("anim_player"));
	if (src_anim == nullptr || dst_anim == nullptr) {
		return;
	}
	if (dst_anim->get_current_animation() != src_anim->get_current_animation()) {
		dst_anim->play(src_anim->get_current_animation(), 0.0);
	}
	dst_anim->set_speed_scale(src_anim->get_speed_scale());
	dst_anim->seek(src_anim->get_current_animation_position(), true);
}

// The debug menu's character swap only touches the real player's body: the mirror double is a second, independent PlayerBody instance that has to be told
// separately to become the same skin.
void DebugMirror::_on_player_character_changed(Object *p_body) {
	PlayerBody *body = Object::cast_to<PlayerBody>(p_body);
	PlayerBody *mirror_body = Object::cast_to<PlayerBody>(get_node_or_null(NodePath("MirrorBody")));
	if (body != nullptr && mirror_body != nullptr) {
		mirror_body->swap_character(body->get_character_scene());
	}
}

// ---------------------------------------------------------------------------------------------------------
// RoomRecord / ConnectionRecord

void RoomRecord::_bind_methods() {
#define RR_PROP(NAME, TYPE)                                                      \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &RoomRecord::get_##NAME);       \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &RoomRecord::set_##NAME); \
	ADD_PROPERTY(PropertyInfo(TYPE, #NAME), "set_" #NAME, "get_" #NAME);
	RR_PROP(type_id, Variant::STRING_NAME)
	RR_PROP(rect, Variant::RECT2)
	RR_PROP(elevation, Variant::FLOAT)
	RR_PROP(rise, Variant::FLOAT)
	RR_PROP(has_stairs, Variant::BOOL)
	RR_PROP(outgoing_side, Variant::INT)
#undef RR_PROP
}

void ConnectionRecord::_bind_methods() {
#define CR_PROP(NAME, TYPE)                                                              \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &ConnectionRecord::get_##NAME);         \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &ConnectionRecord::set_##NAME); \
	ADD_PROPERTY(PropertyInfo(TYPE, #NAME), "set_" #NAME, "get_" #NAME);
	CR_PROP(room_a, Variant::INT)
	CR_PROP(room_b, Variant::INT)
	CR_PROP(side, Variant::INT)
	CR_PROP(wall_axis_min, Variant::FLOAT)
	CR_PROP(wall_axis_max, Variant::FLOAT)
	CR_PROP(door_height, Variant::FLOAT)
#undef CR_PROP
}

// ---------------------------------------------------------------------------------------------------------
// ProceduralRoomGenerator

namespace {
const double HUMAN_WIDTH = 1.0;
const double MIN_ROOM_PADDING = 1.0;
const int MAX_CONNECTION_ATTEMPTS = 20;
const int MAX_TOTAL_ATTEMPTS = 2000;
const double DOOR_CORNER_MARGIN = 0.3; // matches the preview's WALL_THICKNESS
const double DOOR_HEIGHT_MIN = 2.0;
const double DOOR_HEIGHT_MAX = 4.0; // matches the preview's WALL_HEIGHT: a door can't exceed its own wall

// Weighted room types. "room" is a square with a randomized side length; "corridor" is always elongated along whichever axis points away from its connecting
// wall, with a fixed narrow width across it. "ramp" is shaped like a corridor but also climbs or descends by a random rise over its random run.
struct RoomType {
	const char *id;
	double weight;
	double square_min, square_max;
	double width_min, width_max;
	double length_min, length_max;
	double rise_min, rise_max;
	double stairs_chance;
};
const RoomType ROOM_TYPES[3] = {
	{ "room", 60.0, 4.0, 30.0, 0, 0, 0, 0, 0, 0, 0 },
	{ "corridor", 25.0, 0, 0, 2.0, 4.0, 6.0, 40.0, 0, 0, 0 },
	{ "ramp", 15.0, 0, 0, 2.0, 3.0, 6.0, 16.0, 1.0, 4.0, 0.5 },
};

const RoomType &pick_weighted_type(Ref<RandomNumberGenerator> &p_rng) {
	double total = 0.0;
	for (const RoomType &type : ROOM_TYPES) {
		total += type.weight;
	}
	const double roll = p_rng->randf() * total;
	double cumulative = 0.0;
	for (const RoomType &type : ROOM_TYPES) {
		cumulative += type.weight;
		if (roll <= cumulative) {
			return type;
		}
	}
	return ROOM_TYPES[2];
}

// Builds a candidate room and its connection against `anchor`'s given wall, or returns false if the opening can't fit (e.g. the anchor wall too short for even
// the human-minimum opening) or the side is invalid (a ramp anchor can only be extended from its own outgoing/far end). Does not check collisions.
bool try_place_room(Ref<RandomNumberGenerator> &p_rng, const Ref<RoomRecord> &p_anchor, int p_anchor_index, int p_side, const RoomType &p_type, Ref<RoomRecord> &r_room, Ref<ConnectionRecord> &r_connection) {
	// A ramp/staircase only has one valid attachment point: its far end.
	if (p_anchor->type_id == StringName("ramp") && p_side != p_anchor->outgoing_side) {
		return false;
	}
	const bool away_is_x = p_side == ProceduralRoomGenerator::EAST || p_side == ProceduralRoomGenerator::WEST;
	const double anchor_wall_length = away_is_x ? p_anchor->rect.size.y : p_anchor->rect.size.x;
	double new_width;
	double new_length; // along the away axis
	const String type_id = p_type.id;
	if (type_id == "corridor" || type_id == "ramp") {
		new_width = p_rng->randf_range(p_type.width_min, p_type.width_max);
		new_length = p_rng->randf_range(p_type.length_min, p_type.length_max);
	} else {
		const double square_size = p_rng->randf_range(p_type.square_min, p_type.square_max);
		new_width = square_size;
		new_length = square_size;
	}
	const double new_wall_length = new_width;
	const double opening_size = p_rng->randf_range(HUMAN_WIDTH, Math::min(anchor_wall_length, new_wall_length));
	if (opening_size < HUMAN_WIDTH) {
		return false;
	}
	// Keeps the opening off both rooms' own corners by at least a wall's thickness (falling back to a tighter fit only when the wall is too short to afford it).
	const double anchor_margin = Math::min(DOOR_CORNER_MARGIN, (anchor_wall_length - opening_size) * 0.5);
	const double anchor_wall_start = away_is_x ? p_anchor->rect.position.y : p_anchor->rect.position.x;
	const double opening_start = p_rng->randf_range(anchor_wall_start + anchor_margin, anchor_wall_start + anchor_wall_length - opening_size - anchor_margin);
	const double opening_center = opening_start + opening_size * 0.5;
	double new_wall_start = opening_center - new_wall_length * 0.5;
	// Keep the opening fully inside the new room's own wall segment too, with the same corner margin.
	const double new_margin = Math::min(DOOR_CORNER_MARGIN, (new_wall_length - opening_size) * 0.5);
	new_wall_start = CLAMP(new_wall_start, opening_start + opening_size - new_wall_length + new_margin, opening_start - new_margin);

	Ref<RoomRecord> candidate;
	candidate.instantiate();
	candidate->type_id = StringName(type_id);
	candidate->outgoing_side = p_side;
	// Collapses to plain anchor.elevation for every non-ramp anchor, since their rise is always 0.
	candidate->elevation = p_anchor->elevation + p_anchor->rise;
	if (type_id == "ramp") {
		const double rise_magnitude = p_rng->randf_range(p_type.rise_min, p_type.rise_max);
		candidate->rise = rise_magnitude * (p_rng->randf() < 0.5 ? 1.0 : -1.0);
		candidate->has_stairs = p_rng->randf() < p_type.stairs_chance;
	}
	double along_axis_position = 0.0;
	switch (p_side) {
		case ProceduralRoomGenerator::NORTH:
			along_axis_position = p_anchor->rect.position.y - new_length;
			break;
		case ProceduralRoomGenerator::SOUTH:
			along_axis_position = p_anchor->rect.position.y + p_anchor->rect.size.y;
			break;
		case ProceduralRoomGenerator::EAST:
			along_axis_position = p_anchor->rect.position.x + p_anchor->rect.size.x;
			break;
		case ProceduralRoomGenerator::WEST:
			along_axis_position = p_anchor->rect.position.x - new_length;
			break;
		default:
			break;
	}
	if (away_is_x) {
		candidate->rect = Rect2(Vector2(along_axis_position, new_wall_start), Vector2(new_length, new_wall_length));
	} else {
		candidate->rect = Rect2(Vector2(new_wall_start, along_axis_position), Vector2(new_wall_length, new_length));
	}
	Ref<ConnectionRecord> connection;
	connection.instantiate();
	connection->room_a = p_anchor_index;
	connection->side = p_side;
	connection->wall_axis_min = opening_start;
	connection->wall_axis_max = opening_start + opening_size;
	connection->door_height = p_rng->randf_range(DOOR_HEIGHT_MIN, DOOR_HEIGHT_MAX);
	r_room = candidate;
	r_connection = connection;
	return true;
}

bool collides_with_any(const Rect2 &p_rect, const std::vector<Ref<RoomRecord>> &p_rooms, int p_skip_index) {
	const Rect2 padded = p_rect.grow(MIN_ROOM_PADDING * 0.5);
	for (size_t i = 0; i < p_rooms.size(); i++) {
		if ((int)i == p_skip_index) {
			continue;
		}
		if (padded.intersects(p_rooms[i]->rect.grow(MIN_ROOM_PADDING * 0.5))) {
			return true;
		}
	}
	return false;
}
} // namespace

void ProceduralRoomGenerator::_bind_methods() {
	BIND_ENUM_CONSTANT(NORTH);
	BIND_ENUM_CONSTANT(SOUTH);
	BIND_ENUM_CONSTANT(EAST);
	BIND_ENUM_CONSTANT(WEST);
	ClassDB::bind_static_method("ProceduralRoomGenerator", D_METHOD("generate", "target_room_count", "generation_seed"), &ProceduralRoomGenerator::generate);
}

Dictionary ProceduralRoomGenerator::generate(int p_target_room_count, int p_generation_seed) {
	Ref<RandomNumberGenerator> rng;
	rng.instantiate();
	int64_t generation_seed = p_generation_seed;
	if (generation_seed == 0) {
		rng->randomize();
		generation_seed = rng->get_seed();
	} else {
		rng->set_seed(generation_seed);
	}
	std::vector<Ref<RoomRecord>> rooms;
	std::vector<Ref<ConnectionRecord>> connections;
	Ref<RoomRecord> first;
	first.instantiate();
	first->type_id = "room";
	const double first_size = rng->randf_range(ROOM_TYPES[0].square_min, ROOM_TYPES[0].square_max);
	first->rect = Rect2(Vector2(-first_size * 0.5, -first_size * 0.5), Vector2(first_size, first_size));
	rooms.push_back(first);
	int anchor_index = 0;
	int total_attempts = 0;
	while ((int)rooms.size() < p_target_room_count && total_attempts < MAX_TOTAL_ATTEMPTS) {
		bool placed = false;
		for (int connection_attempt = 0; connection_attempt < MAX_CONNECTION_ATTEMPTS; connection_attempt++) {
			total_attempts++;
			if (total_attempts >= MAX_TOTAL_ATTEMPTS) {
				break;
			}
			const RoomType &type = pick_weighted_type(rng);
			const int side = rng->randi_range(0, 3);
			const Ref<RoomRecord> anchor = rooms[anchor_index];
			Ref<RoomRecord> candidate;
			Ref<ConnectionRecord> connection;
			if (!try_place_room(rng, anchor, anchor_index, side, type, candidate, connection)) {
				continue;
			}
			if (collides_with_any(candidate->rect, rooms, anchor_index)) {
				continue;
			}
			rooms.push_back(candidate);
			connection->room_b = (int)rooms.size() - 1;
			connections.push_back(connection);
			anchor_index = (int)rooms.size() - 1;
			placed = true;
			break;
		}
		if (!placed) {
			anchor_index = rng->randi_range(0, (int)rooms.size() - 1);
		}
	}
	Array room_array;
	for (const Ref<RoomRecord> &room : rooms) {
		room_array.push_back(room);
	}
	Array connection_array;
	for (const Ref<ConnectionRecord> &connection : connections) {
		connection_array.push_back(connection);
	}
	Dictionary result;
	result["rooms"] = room_array;
	result["connections"] = connection_array;
	result["seed_used"] = generation_seed;
	return result;
}

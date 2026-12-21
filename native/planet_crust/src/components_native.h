#pragma once

// Native ports of the small gameplay components: components/flicker_light.gd, note.gd, ceiling_tile_grid.gd, procedural_room_generator.gd, items/item_catalog.gd,
// objects/object_definition.gd, object_catalog.gd, effects/damage_hit_effect.gd, levels/props/*.gd, levels/nav_bake.gd, levels/debug_mirror.gd and
// ui/title_screen.gd.

#include <godot_cpp/classes/area3d.hpp>
#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/label3d.hpp>
#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/navigation_region3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/omni_light3d.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/resource.hpp>
#include <godot_cpp/classes/spot_light3d.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/static_body3d.hpp>
#include <godot_cpp/classes/tween.hpp>
#include <godot_cpp/core/binder_common.hpp>
#include <godot_cpp/variant/typed_array.hpp>

#include "game_items_native.h"

namespace godot {

// Layered-sine energy flicker for an unstable fluorescent-light feel. base_energy should match whatever light_energy was set to in the editor.
class FlickerOmniLight : public OmniLight3D {
	GDCLASS(FlickerOmniLight, OmniLight3D)

	double base_energy = 4.5;
	double flicker_amount = 0.6;
	double flicker_speed = 8.0;
	double phase_offset = 0.0;

protected:
	static void _bind_methods();

public:
	FlickerOmniLight();
	void _process(double p_delta) override;
	double get_base_energy() const { return base_energy; }
	void set_base_energy(double p_value) { base_energy = p_value; }
	double get_flicker_amount() const { return flicker_amount; }
	void set_flicker_amount(double p_value) { flicker_amount = p_value; }
	double get_flicker_speed() const { return flicker_speed; }
	void set_flicker_speed(double p_value) { flicker_speed = p_value; }
};

class FlickerSpotLight : public SpotLight3D {
	GDCLASS(FlickerSpotLight, SpotLight3D)

	double base_energy = 4.5;
	double flicker_amount = 0.6;
	double flicker_speed = 8.0;
	double phase_offset = 0.0;

protected:
	static void _bind_methods();

public:
	FlickerSpotLight();
	void _process(double p_delta) override;
	double get_base_energy() const { return base_energy; }
	void set_base_energy(double p_value) { base_energy = p_value; }
	double get_flicker_amount() const { return flicker_amount; }
	void set_flicker_amount(double p_value) { flicker_amount = p_value; }
	double get_flicker_speed() const { return flicker_speed; }
	void set_flicker_speed(double p_value) { flicker_speed = p_value; }
};

// A readable document; opens the HUD note overlay.
class Note : public Area3D {
	GDCLASS(Note, Area3D)

	String text;

protected:
	static void _bind_methods();

public:
	String get_text() const { return text; }
	void set_text(const String &p_value) { text = p_value; }
	void _on_interactable_interacted(Node3D *p_player);
};

// Explicit list of gameplay items available to systems such as debug tooling.
class ItemCatalog : public Resource {
	GDCLASS(ItemCatalog, Resource)

	TypedArray<Resource> items;

protected:
	static void _bind_methods();

public:
	TypedArray<Resource> get_items() const { return items; }
	void set_items(const TypedArray<Resource> &p_value) { items = p_value; }
};

// Catalog metadata for one reusable 3D object.
class ObjectDefinition : public Resource {
	GDCLASS(ObjectDefinition, Resource)

	StringName id;
	String display_name;
	StringName category = "Uncategorized";
	PackedStringArray tags;
	Ref<PackedScene> scene;
	double preview_scale = 1.0;
	Vector3 preview_rotation_degrees;
	Vector3 preview_offset;

protected:
	static void _bind_methods();

public:
	StringName get_id() const { return id; }
	void set_id(const StringName &p_value) { id = p_value; }
	String get_display_name() const { return display_name; }
	void set_display_name(const String &p_value) { display_name = p_value; }
	StringName get_category() const { return category; }
	void set_category(const StringName &p_value) { category = p_value; }
	PackedStringArray get_tags() const { return tags; }
	void set_tags(const PackedStringArray &p_value) { tags = p_value; }
	Ref<PackedScene> get_scene() const { return scene; }
	void set_scene(const Ref<PackedScene> &p_value) { scene = p_value; }
	double get_preview_scale() const { return preview_scale; }
	void set_preview_scale(double p_value) { preview_scale = p_value; }
	Vector3 get_preview_rotation_degrees() const { return preview_rotation_degrees; }
	void set_preview_rotation_degrees(const Vector3 &p_value) { preview_rotation_degrees = p_value; }
	Vector3 get_preview_offset() const { return preview_offset; }
	void set_preview_offset(const Vector3 &p_value) { preview_offset = p_value; }
	bool matches(const String &p_query, const StringName &p_category_filter = StringName()) const;
};

// Explicit collection of reusable object definitions.
class ObjectCatalog : public Resource {
	GDCLASS(ObjectCatalog, Resource)

	StringName id;
	String display_name;
	TypedArray<ObjectDefinition> entries;

protected:
	static void _bind_methods();

public:
	StringName get_id() const { return id; }
	void set_id(const StringName &p_value) { id = p_value; }
	String get_display_name() const { return display_name; }
	void set_display_name(const String &p_value) { display_name = p_value; }
	TypedArray<ObjectDefinition> get_entries() const { return entries; }
	void set_entries(const TypedArray<ObjectDefinition> &p_value) { entries = p_value; }
	PackedStringArray categories() const;
	TypedArray<ObjectDefinition> filtered(const String &p_query = String(), const StringName &p_category_filter = StringName()) const;
	Ref<ObjectDefinition> find_by_id(const StringName &p_object_id) const;
};

// Brief world-space burst spawned by weapons at an applied-damage contact.
class DamageHitEffect : public Node3D {
	GDCLASS(DamageHitEffect, Node3D)

	static constexpr int PARTICLE_COUNT = 7;
	static constexpr double PARTICLE_RADIUS = 0.025;
	static constexpr double BURST_DURATION = 0.28;

protected:
	static void _bind_methods();

public:
	static void spawn(Node *p_parent, const Vector3 &p_hit_position, const Vector3 &p_hit_normal);
	void _emit_burst(const Vector3 &p_hit_normal);
};

// Hinged door. The root node is the hinge; the panel hangs off it on +X. Optionally locked behind a key Item, which is consumed on unlock.
class Door : public Node3D {
	GDCLASS(Door, Node3D)

	double open_angle_deg = 100.0;
	double swing_time = 0.8;
	bool locked = false;
	Ref<Item> required_item;
	bool open = false;
	bool busy = false;
	Interactable *interactable = nullptr;

	void _on_swing_done();

protected:
	static void _bind_methods();

public:
	void _ready() override;
	double get_open_angle_deg() const { return open_angle_deg; }
	void set_open_angle_deg(double p_value) { open_angle_deg = p_value; }
	double get_swing_time() const { return swing_time; }
	void set_swing_time(double p_value) { swing_time = p_value; }
	bool get_locked() const { return locked; }
	void set_locked(bool p_value) { locked = p_value; }
	Ref<Item> get_required_item() const { return required_item; }
	void set_required_item(const Ref<Item> &p_value) { required_item = p_value; }
	void _on_interactable_interacted(Node3D *p_player);
};

// Shooting-range dummy: red flash on hit, topples and goes inert on death. Damage arrives through the Health child.
class TargetDummy : public StaticBody3D {
	GDCLASS(TargetDummy, StaticBody3D)

	Health *health = nullptr;
	Ref<StandardMaterial3D> mat;
	Ref<Tween> flash_tween;

protected:
	static void _bind_methods();

public:
	void _ready() override;
	void _on_damaged(double p_amount);
	void _on_died();
};

// Debug-room action preview using the same Interactable contract as gameplay.
class AnimationStation : public Area3D {
	GDCLASS(AnimationStation, Area3D)

	String display_name = "ANIMATION";
	StringName animation_name = "unarmed_interact";
	double animation_speed = 1.0;
	bool enable_torch = false;
	Label3D *label = nullptr;
	Interactable *interactable = nullptr;

protected:
	static void _bind_methods();

public:
	void _ready() override;
	String get_display_name() const { return display_name; }
	void set_display_name(const String &p_value) { display_name = p_value; }
	StringName get_animation_name() const { return animation_name; }
	void set_animation_name(const StringName &p_value) { animation_name = p_value; }
	double get_animation_speed() const { return animation_speed; }
	void set_animation_speed(double p_value) { animation_speed = p_value; }
	bool get_enable_torch() const { return enable_torch; }
	void set_enable_torch(bool p_value) { enable_torch = p_value; }
	void _on_interactable_interacted(Node3D *p_player);
};

// Bakes the navmesh from the room's own geometry at startup, since there's no pre-baked NavigationMesh resource checked in.
class NavBake : public NavigationRegion3D {
	GDCLASS(NavBake, NavigationRegion3D)

	TypedArray<NodePath> source_paths;

	void _bake();

protected:
	static void _bind_methods();

public:
	NavBake();
	void _ready() override;
	TypedArray<NodePath> get_source_paths() const { return source_paths; }
	void set_source_paths(const TypedArray<NodePath> &p_value) { source_paths = p_value; }
};

// Main menu shown on launch: "New Game" opens the parametric human editor, which continues into the planet lab.
class TitleScreen : public Control {
	GDCLASS(TitleScreen, Control)

protected:
	static void _bind_methods();

public:
	void _ready() override;
	void _on_new_game_pressed();
	void _on_quit_pressed();
};

// Real physical ceiling tile panels sitting in a distinct grid-colored backing, instead of a painted-on seam line. Local origin is the flush mount point
// against the room's structural ceiling; both the backing and the tile panels hang below it (-Y).
class CeilingTileGrid : public Node3D {
	GDCLASS(CeilingTileGrid, Node3D)

	double width = 36.0;
	double depth = 36.0;
	double tile_size = 1.2;
	double tile_size_z = 0.0; // 0 = reuse tile_size (square tiles)
	double tile_gap = 0.04;
	double tile_thickness = 0.004;
	double backing_thickness = 0.006;
	Ref<Material> tile_material;
	Ref<Material> grid_material;

	void _build_backing();
	void _build_tiles();

protected:
	static void _bind_methods();

public:
	void _ready() override;
#define CTG_ACCESS(NAME, TYPE) \
	TYPE get_##NAME() const { return NAME; } \
	void set_##NAME(TYPE p_value) { NAME = p_value; }
	CTG_ACCESS(width, double)
	CTG_ACCESS(depth, double)
	CTG_ACCESS(tile_size, double)
	CTG_ACCESS(tile_size_z, double)
	CTG_ACCESS(tile_gap, double)
	CTG_ACCESS(tile_thickness, double)
	CTG_ACCESS(backing_thickness, double)
	CTG_ACCESS(tile_material, Ref<Material>)
	CTG_ACCESS(grid_material, Ref<Material>)
#undef CTG_ACCESS
};

// Fake mirror: a second copy of the player's body stands behind the glass and is puppeted every frame to mirror the real player.
class DebugMirror : public Node3D {
	GDCLASS(DebugMirror, Node3D)

	double mirror_z = 0.0;
	bool character_signal_connected = false;

protected:
	static void _bind_methods();

public:
	void _ready() override;
	void _process(double p_delta) override;
	void _on_player_character_changed(Object *p_body);
};

// One generated room: position = min corner, size = (width along X, depth along Z).
class RoomRecord : public RefCounted {
	GDCLASS(RoomRecord, RefCounted)

public:
	StringName type_id;
	Rect2 rect;
	double elevation = 0.0; // floor height at this room's incoming end
	double rise = 0.0; // signed floor-height change to the outgoing end; nonzero only for "ramp"
	bool has_stairs = false;
	int outgoing_side = -1; // Side this room continues "forward" through, for ramp anchoring

protected:
	static void _bind_methods();

public:
#define RR_ACCESS(NAME, TYPE) \
	TYPE get_##NAME() const { return NAME; } \
	void set_##NAME(TYPE p_value) { NAME = p_value; }
	RR_ACCESS(type_id, StringName)
	RR_ACCESS(rect, Rect2)
	RR_ACCESS(elevation, double)
	RR_ACCESS(rise, double)
	RR_ACCESS(has_stairs, bool)
	RR_ACCESS(outgoing_side, int)
#undef RR_ACCESS
};

class ConnectionRecord : public RefCounted {
	GDCLASS(ConnectionRecord, RefCounted)

public:
	int room_a = 0; // index into the generated rooms array (the anchor)
	int room_b = 0; // index into the generated rooms array (the new room)
	int side = 0; // which wall of room_a the connection sits on
	double wall_axis_min = 0.0; // opening's extent along the shared wall, world space
	double wall_axis_max = 0.0;
	double door_height = 0.0;

protected:
	static void _bind_methods();

public:
#define CR_ACCESS(NAME, TYPE) \
	TYPE get_##NAME() const { return NAME; } \
	void set_##NAME(TYPE p_value) { NAME = p_value; }
	CR_ACCESS(room_a, int)
	CR_ACCESS(room_b, int)
	CR_ACCESS(side, int)
	CR_ACCESS(wall_axis_min, double)
	CR_ACCESS(wall_axis_max, double)
	CR_ACCESS(door_height, double)
#undef CR_ACCESS
};

// Phase 1 of docs/procedural_room_generation_plan.md: generates a finite, seeded batch of connected rooms as plain data (no 3D nodes).
class ProceduralRoomGenerator : public RefCounted {
	GDCLASS(ProceduralRoomGenerator, RefCounted)

public:
	enum Side { NORTH, SOUTH, EAST, WEST };

protected:
	static void _bind_methods();

public:
	static Dictionary generate(int p_target_room_count, int p_generation_seed);
};

} // namespace godot

VARIANT_ENUM_CAST(godot::ProceduralRoomGenerator::Side);

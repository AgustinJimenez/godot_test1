#pragma once

// Native ports of the small gameplay data classes the player and the enemies share (they were GDScript): DamageInfo, WeaponStats, GripArea, Item, Health, Inventory, ItemPickup, MeleeWeapon.
// The HUD, the enemies and the scenes still script against them by name, with the same properties, methods and signals as before.

#include <godot_cpp/classes/area3d.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/resource.hpp>
#include <godot_cpp/classes/shape3d.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/vector3.hpp>

namespace godot {

class DamageInfo : public RefCounted {
	GDCLASS(DamageInfo, RefCounted)

public:
	enum Type { BLUNT, SLASH, PIERCE, BULLET, CLAW, BITE, FIRE, FALL, GENERIC, ACID };
	enum Zone { BODY, HEAD, LIMB };

	double amount = 0.0;
	int type = GENERIC;
	int zone = BODY;
	uint64_t source_id = 0; // whoever caused it (the player, an enemy, a trap): enemies turn on it
	Vector3 position; // world point of the hit
	Vector3 normal = Vector3(0, 1, 0);
	Vector3 direction; // the way the blow travels
	double knockback = 0.0;
	double stagger = 0.0;
	bool critical = false;

protected:
	static void _bind_methods();

public:
	double get_amount() const { return amount; }
	void set_amount(double p_value) { amount = p_value; }
	int get_type() const { return type; }
	void set_type(int p_value) { type = p_value; }
	int get_zone() const { return zone; }
	void set_zone(int p_value) { zone = p_value; }
	Object *get_source() const;
	void set_source(Object *p_value);
	Vector3 get_position() const { return position; }
	void set_position(const Vector3 &p_value) { position = p_value; }
	Vector3 get_normal() const { return normal; }
	void set_normal(const Vector3 &p_value) { normal = p_value; }
	Vector3 get_direction() const { return direction; }
	void set_direction(const Vector3 &p_value) { direction = p_value; }
	double get_knockback() const { return knockback; }
	void set_knockback(double p_value) { knockback = p_value; }
	double get_stagger() const { return stagger; }
	void set_stagger(double p_value) { stagger = p_value; }
	bool get_critical() const { return critical; }
	void set_critical(bool p_value) { critical = p_value; }

	static Ref<DamageInfo> make(double p_damage, int p_type = GENERIC, Object *p_from = nullptr);
	Ref<DamageInfo> at(const Vector3 &p_point, const Vector3 &p_normal = Vector3(0, 1, 0), const Vector3 &p_along = Vector3());
	Ref<DamageInfo> pushing(double p_speed, double p_flinch = 0.0);
	bool is_ranged() const;
	static String type_name(int p_type);
	Ref<DamageInfo> duplicate_at(const Vector3 &p_point, const Vector3 &p_normal, const Vector3 &p_along);
};

class WeaponStats : public Resource {
	GDCLASS(WeaponStats, Resource)

public:
	String display_name;
	double damage = 25.0;
	int damage_type = DamageInfo::BULLET;
	double weapon_range = 40.0;
	double falloff_start = 20.0;
	double falloff_scale = 0.5;
	double rounds_per_minute = 170.0;
	int pellets = 1;
	double pellet_damage_scale = 1.0;
	double spread_degrees = 0.0;
	int penetration = 0;
	double knockback = 0.0;
	double stagger = 0.0;
	double noise_radius = 0.0;
	int magazine_size = 0;
	double reload_seconds = 1.4;

protected:
	static void _bind_methods();

public:
#define WS_ACCESS(NAME, TYPE) \
	TYPE get_##NAME() const { return NAME; } \
	void set_##NAME(TYPE p_value) { NAME = p_value; }
	WS_ACCESS(display_name, String)
	WS_ACCESS(damage, double)
	WS_ACCESS(damage_type, int)
	WS_ACCESS(weapon_range, double)
	WS_ACCESS(falloff_start, double)
	WS_ACCESS(falloff_scale, double)
	WS_ACCESS(rounds_per_minute, double)
	WS_ACCESS(pellets, int)
	WS_ACCESS(pellet_damage_scale, double)
	WS_ACCESS(spread_degrees, double)
	WS_ACCESS(penetration, int)
	WS_ACCESS(knockback, double)
	WS_ACCESS(stagger, double)
	WS_ACCESS(noise_radius, double)
	WS_ACCESS(magazine_size, int)
	WS_ACCESS(reload_seconds, double)
#undef WS_ACCESS
	double fire_interval() const;
	double damage_at(double p_distance) const;
	Ref<DamageInfo> make_hit(double p_distance, const Vector3 &p_point, const Vector3 &p_surface_normal, const Vector3 &p_direction, Object *p_from = nullptr) const;
};

class GripArea : public Resource {
	GDCLASS(GripArea, Resource)

public:
	enum Kind { SPHERE, CAPSULE, BOX };

	int kind = CAPSULE;
	Transform3D transform;
	double radius = 0.02;
	double height = 0.12;
	Vector3 size = Vector3(0.03f, 0.1f, 0.03f);
	double touch_reach = 0.006;
	double palm_room = 0.0;
	double hand_shift = 0.0;
	bool fingers_close = true;

protected:
	static void _bind_methods();

public:
	int get_kind() const { return kind; }
	void set_kind(int p_value) { kind = p_value; }
	Transform3D get_transform() const { return transform; }
	void set_transform(const Transform3D &p_value) { transform = p_value; }
	double get_radius() const { return radius; }
	void set_radius(double p_value) { radius = p_value; }
	double get_height() const { return height; }
	void set_height(double p_value) { height = p_value; }
	Vector3 get_size() const { return size; }
	void set_size(const Vector3 &p_value) { size = p_value; }
	double get_touch_reach() const { return touch_reach; }
	void set_touch_reach(double p_value) { touch_reach = p_value; }
	double get_palm_room() const { return palm_room; }
	void set_palm_room(double p_value) { palm_room = p_value; }
	double get_hand_shift() const { return hand_shift; }
	void set_hand_shift(double p_value) { hand_shift = p_value; }
	bool get_fingers_close() const { return fingers_close; }
	void set_fingers_close(bool p_value) { fingers_close = p_value; }

	Vector3 center() const;
	Vector3 axis() const;
	Vector3 down() const;
	double thickness() const;
	double half_length() const;
	double distance(const Vector3 &p_point) const;
	Ref<Shape3D> to_shape() const;
	void from_shape(const Ref<Shape3D> &p_shape);
};

class Item : public Resource {
	GDCLASS(Item, Resource)

public:
	enum Kind { CONSUMABLE, KEY, AMMO, WEAPON, MISC };

	StringName id;
	String display_name;
	String description;
	int kind = MISC;
	int max_stack = 1;
	Ref<Texture2D> icon;
	int heal_amount = 0;
	Ref<PackedScene> world_scene;
	double world_scale = 1.0;
	Vector3 world_rotation_degrees;
	Vector3 world_offset;
	StringName held_bone = "RightHand";
	double held_scale = 1.0;
	bool held_two_handed = false;
	Vector3 held_position;
	Ref<GripArea> grip_area;
	double grip_closure = 0.0;
	bool grip_hull_inside = true;
	Vector3 held_rotation_degrees;
	int held_fit = 0;
	double grip_tilt_degrees = 0.0;
	int carry_pose = 0;
	double melee_damage = 0.0;
	Ref<WeaponStats> weapon_stats;
	double melee_range = 1.35;

protected:
	static void _bind_methods();

public:
	StringName get_id() const { return id; }
	void set_id(const StringName &p_value) { id = p_value; }
	String get_display_name() const { return display_name; }
	void set_display_name(const String &p_value) { display_name = p_value; }
	String get_description() const { return description; }
	void set_description(const String &p_value) { description = p_value; }
	int get_kind() const { return kind; }
	void set_kind(const int &p_value) { kind = p_value; }
	int get_max_stack() const { return max_stack; }
	void set_max_stack(const int &p_value) { max_stack = p_value; }
	Ref<Texture2D> get_icon() const { return icon; }
	void set_icon(const Ref<Texture2D> &p_value) { icon = p_value; }
	int get_heal_amount() const { return heal_amount; }
	void set_heal_amount(const int &p_value) { heal_amount = p_value; }
	Ref<PackedScene> get_world_scene() const { return world_scene; }
	void set_world_scene(const Ref<PackedScene> &p_value) { world_scene = p_value; }
	double get_world_scale() const { return world_scale; }
	void set_world_scale(const double &p_value) { world_scale = p_value; }
	Vector3 get_world_rotation_degrees() const { return world_rotation_degrees; }
	void set_world_rotation_degrees(const Vector3 &p_value) { world_rotation_degrees = p_value; }
	Vector3 get_world_offset() const { return world_offset; }
	void set_world_offset(const Vector3 &p_value) { world_offset = p_value; }
	StringName get_held_bone() const { return held_bone; }
	void set_held_bone(const StringName &p_value) { held_bone = p_value; }
	double get_held_scale() const { return held_scale; }
	void set_held_scale(const double &p_value) { held_scale = p_value; }
	bool get_held_two_handed() const { return held_two_handed; }
	void set_held_two_handed(const bool &p_value) { held_two_handed = p_value; }
	Vector3 get_held_position() const { return held_position; }
	void set_held_position(const Vector3 &p_value) { held_position = p_value; }
	Ref<GripArea> get_grip_area() const { return grip_area; }
	void set_grip_area(const Ref<GripArea> &p_value) { grip_area = p_value; }
	double get_grip_closure() const { return grip_closure; }
	void set_grip_closure(const double &p_value) { grip_closure = p_value; }
	bool get_grip_hull_inside() const { return grip_hull_inside; }
	void set_grip_hull_inside(const bool &p_value) { grip_hull_inside = p_value; }
	Vector3 get_held_rotation_degrees() const { return held_rotation_degrees; }
	void set_held_rotation_degrees(const Vector3 &p_value) { held_rotation_degrees = p_value; }
	int get_held_fit() const { return held_fit; }
	void set_held_fit(const int &p_value) { held_fit = p_value; }
	double get_grip_tilt_degrees() const { return grip_tilt_degrees; }
	void set_grip_tilt_degrees(const double &p_value) { grip_tilt_degrees = p_value; }
	int get_carry_pose() const { return carry_pose; }
	void set_carry_pose(const int &p_value) { carry_pose = p_value; }
	double get_melee_damage() const { return melee_damage; }
	void set_melee_damage(const double &p_value) { melee_damage = p_value; }
	Ref<WeaponStats> get_weapon_stats() const { return weapon_stats; }
	void set_weapon_stats(const Ref<WeaponStats> &p_value) { weapon_stats = p_value; }
	double get_melee_range() const { return melee_range; }
	void set_melee_range(const double &p_value) { melee_range = p_value; }
	Vector3 grip_hand_point() const;
	Vector3 grip_point() const;
	Vector3 grip_axis_dir() const;
	Vector3 grip_down_dir() const;
	double grip_thickness() const;
	double grip_half_len() const;
	double grip_palm_room() const;
	bool has_finger_grip() const;
};

class Health : public Node {
	GDCLASS(Health, Node)

public:
	double max_health = 100.0;
	Dictionary resistances;
	double armor = 0.0;
	double head_multiplier = 2.0;
	double limb_multiplier = 0.75;
	double head_height = 1.5;
	double limb_height = 0.55;
	double current = 100.0;
	Ref<DamageInfo> last_hit;

protected:
	static void _bind_methods();

public:
	void _ready() override;
	bool is_dead() const { return current <= 0.0; }
	double apply_damage(double p_amount);
	int zone_for_point(const Vector3 &p_point) const;
	double damage_for(const Ref<DamageInfo> &p_info) const;
	double apply_hit(const Ref<DamageInfo> &p_info);
	double heal(double p_amount);

#define H_ACCESS(NAME, TYPE) \
	TYPE get_##NAME() const { return NAME; } \
	void set_##NAME(TYPE p_value) { NAME = p_value; }
	H_ACCESS(max_health, double)
	H_ACCESS(resistances, Dictionary)
	H_ACCESS(armor, double)
	H_ACCESS(head_multiplier, double)
	H_ACCESS(limb_multiplier, double)
	H_ACCESS(head_height, double)
	H_ACCESS(limb_height, double)
	H_ACCESS(current, double)
	H_ACCESS(last_hit, Ref<DamageInfo>)
#undef H_ACCESS
};

class Inventory : public Node {
	GDCLASS(Inventory, Node)

public:
	int capacity = 8;
	Array slots; // each slot is {} (empty) or {"item": Item, "count": int}

protected:
	static void _bind_methods();

public:
	void _ready() override;
	int get_capacity() const { return capacity; }
	void set_capacity(int p_value) { capacity = p_value; }
	Array get_slots() const { return slots; }
	void set_slots(const Array &p_value) { slots = p_value; }
	int add_item(const Ref<Item> &p_item, int p_count = 1);
	int count_of(const Ref<Item> &p_item) const;
	void remove_item(const Ref<Item> &p_item, int p_count = 1);
	void remove_at(int p_index, int p_count = 1);
};

class ItemPickup : public Area3D {
	GDCLASS(ItemPickup, Area3D)

public:
	Ref<Item> item;
	int count = 1;
	Node *interactable = nullptr;
	Node3D *visual_anchor = nullptr;
	Node3D *fallback_mesh = nullptr;

protected:
	static void _bind_methods();

public:
	void _ready() override;
	Ref<Item> get_item() const { return item; }
	void set_item(const Ref<Item> &p_value) { item = p_value; }
	int get_count() const { return count; }
	void set_count(int p_value) { count = p_value; }
	void _load_item_visual();
	void _on_interactable_interacted(Node3D *p_player);
	void _auto_equip_if_empty_handed(Node3D *p_player);
};

class Interactable : public Node {
	GDCLASS(Interactable, Node)

public:
	String prompt = "Interact";
	bool enabled = true;
	StringName animation_name = "unarmed_interact";

protected:
	static void _bind_methods();

public:
	String get_prompt() const { return prompt; }
	void set_prompt(const String &p_value) { prompt = p_value; }
	bool get_enabled() const { return enabled; }
	void set_enabled(bool p_value) { enabled = p_value; }
	StringName get_animation_name() const { return animation_name; }
	void set_animation_name(const StringName &p_value) { animation_name = p_value; }
	void interact(Node3D *p_player);
};

class MeleeWeapon : public Node {
	GDCLASS(MeleeWeapon, Node)

public:
	double hit_radius = 0.55;
	double default_knockback = 2.5;
	double default_stagger = 0.3;
	double hit_noise_radius = 8.0;

protected:
	static void _bind_methods();

public:
	double get_hit_radius() const { return hit_radius; }
	void set_hit_radius(double p_value) { hit_radius = p_value; }
	double get_default_knockback() const { return default_knockback; }
	void set_default_knockback(double p_value) { default_knockback = p_value; }
	double get_default_stagger() const { return default_stagger; }
	void set_default_stagger(double p_value) { default_stagger = p_value; }
	double get_hit_noise_radius() const { return hit_noise_radius; }
	void set_hit_noise_radius(double p_value) { hit_noise_radius = p_value; }

	bool attack(Camera3D *p_camera, double p_damage, double p_range);
	bool attack_from(const Ref<World3D> &p_world, const Vector3 &p_origin, const Vector3 &p_forward, double p_damage, double p_range, int p_damage_type = DamageInfo::BLUNT, Object *p_source = nullptr, const Ref<WeaponStats> &p_stats = Ref<WeaponStats>());
	Vector3 _spawn_hit_effect(const Ref<World3D> &p_world, const Vector3 &p_origin, Node3D *p_target);
};

} // namespace godot

VARIANT_ENUM_CAST(godot::DamageInfo::Type);
VARIANT_ENUM_CAST(godot::DamageInfo::Zone);
VARIANT_ENUM_CAST(godot::GripArea::Kind);
VARIANT_ENUM_CAST(godot::Item::Kind);

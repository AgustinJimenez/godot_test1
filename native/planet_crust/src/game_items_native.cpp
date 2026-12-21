#include "game_items_native.h"
#include "enemies_native.h"

#include <godot_cpp/classes/box_shape3d.hpp>
#include <godot_cpp/classes/capsule_shape3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/physics_shape_query_parameters3d.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/sphere_shape3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include "components_native.h"

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

Object *live(uint64_t p_id) {
	return p_id == 0 ? nullptr : ObjectDB::get_instance(p_id);
}

} // namespace

// ---------------------------------------------------------------------------------------------------------
// DamageInfo

void DamageInfo::_bind_methods() {
	BIND_ENUM_CONSTANT(BLUNT);
	BIND_ENUM_CONSTANT(SLASH);
	BIND_ENUM_CONSTANT(PIERCE);
	BIND_ENUM_CONSTANT(BULLET);
	BIND_ENUM_CONSTANT(CLAW);
	BIND_ENUM_CONSTANT(BITE);
	BIND_ENUM_CONSTANT(FIRE);
	BIND_ENUM_CONSTANT(FALL);
	BIND_ENUM_CONSTANT(GENERIC);
	BIND_ENUM_CONSTANT(ACID);
	BIND_ENUM_CONSTANT(BODY);
	BIND_ENUM_CONSTANT(HEAD);
	BIND_ENUM_CONSTANT(LIMB);
#define PROP(NAME, VARIANT) \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &DamageInfo::get_##NAME); \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &DamageInfo::set_##NAME); \
	ADD_PROPERTY(PropertyInfo(VARIANT, #NAME), "set_" #NAME, "get_" #NAME);
	PROP(amount, Variant::FLOAT)
	PROP(type, Variant::INT)
	PROP(zone, Variant::INT)
	PROP(position, Variant::VECTOR3)
	PROP(normal, Variant::VECTOR3)
	PROP(direction, Variant::VECTOR3)
	PROP(knockback, Variant::FLOAT)
	PROP(stagger, Variant::FLOAT)
	PROP(critical, Variant::BOOL)
#undef PROP
	ClassDB::bind_method(D_METHOD("get_source"), &DamageInfo::get_source);
	ClassDB::bind_method(D_METHOD("set_source", "value"), &DamageInfo::set_source);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "source", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT, "Node"), "set_source", "get_source");
	ClassDB::bind_static_method("DamageInfo", D_METHOD("make", "damage", "damage_type", "from"), &DamageInfo::make, DEFVAL(GENERIC), DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("at", "point", "surface_normal", "along"), &DamageInfo::at, DEFVAL(Vector3(0, 1, 0)), DEFVAL(Vector3()));
	ClassDB::bind_method(D_METHOD("pushing", "speed", "flinch_seconds"), &DamageInfo::pushing, DEFVAL(0.0));
	ClassDB::bind_method(D_METHOD("is_ranged"), &DamageInfo::is_ranged);
	ClassDB::bind_static_method("DamageInfo", D_METHOD("type_name", "damage_type"), &DamageInfo::type_name);
	ClassDB::bind_method(D_METHOD("duplicate_at", "point", "surface_normal", "along"), &DamageInfo::duplicate_at);
}

Object *DamageInfo::get_source() const { return live(source_id); }
void DamageInfo::set_source(Object *p_value) { source_id = p_value != nullptr ? p_value->get_instance_id() : 0; }

Ref<DamageInfo> DamageInfo::make(double p_damage, int p_type, Object *p_from) {
	Ref<DamageInfo> info;
	info.instantiate();
	info->amount = p_damage;
	info->type = p_type;
	info->set_source(p_from);
	return info;
}

Ref<DamageInfo> DamageInfo::at(const Vector3 &p_point, const Vector3 &p_normal, const Vector3 &p_along) {
	position = p_point;
	normal = p_normal;
	direction = p_along.length() > 0.0f ? p_along.normalized() : Vector3();
	return Ref<DamageInfo>(this);
}

Ref<DamageInfo> DamageInfo::pushing(double p_speed, double p_flinch) {
	knockback = p_speed;
	stagger = p_flinch;
	return Ref<DamageInfo>(this);
}

bool DamageInfo::is_ranged() const {
	return type == BULLET || type == PIERCE;
}

String DamageInfo::type_name(int p_type) {
	static const char *const names[10] = { "Blunt", "Slash", "Pierce", "Bullet", "Claw", "Bite", "Fire", "Fall", "Generic", "Acid" };
	return String(names[CLAMP(p_type, 0, 9)]);
}

Ref<DamageInfo> DamageInfo::duplicate_at(const Vector3 &p_point, const Vector3 &p_normal, const Vector3 &p_along) {
	Ref<DamageInfo> copy = make(amount, type, get_source());
	copy->zone = zone;
	copy->critical = critical;
	copy->at(p_point, p_normal, p_along);
	return copy->pushing(knockback, stagger);
}

// ---------------------------------------------------------------------------------------------------------
// WeaponStats

void WeaponStats::_bind_methods() {
#define PROP(NAME, VARIANT) \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &WeaponStats::get_##NAME); \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &WeaponStats::set_##NAME); \
	ADD_PROPERTY(PropertyInfo(VARIANT, #NAME), "set_" #NAME, "get_" #NAME);
	PROP(display_name, Variant::STRING)
	PROP(damage, Variant::FLOAT)
#undef PROP
	ClassDB::bind_method(D_METHOD("get_damage_type"), &WeaponStats::get_damage_type);
	ClassDB::bind_method(D_METHOD("set_damage_type", "value"), &WeaponStats::set_damage_type);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "damage_type", PROPERTY_HINT_ENUM, "Blunt,Slash,Pierce,Bullet,Claw,Bite,Fire,Fall,Generic,Acid"), "set_damage_type", "get_damage_type");
#define PROP(NAME, VARIANT) \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &WeaponStats::get_##NAME); \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &WeaponStats::set_##NAME); \
	ADD_PROPERTY(PropertyInfo(VARIANT, #NAME), "set_" #NAME, "get_" #NAME);
	PROP(weapon_range, Variant::FLOAT)
	PROP(falloff_start, Variant::FLOAT)
#undef PROP
	ClassDB::bind_method(D_METHOD("get_falloff_scale"), &WeaponStats::get_falloff_scale);
	ClassDB::bind_method(D_METHOD("set_falloff_scale", "value"), &WeaponStats::set_falloff_scale);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "falloff_scale", PROPERTY_HINT_RANGE, "0.0,1.0,0.01"), "set_falloff_scale", "get_falloff_scale");
#define PROP(NAME, VARIANT) \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &WeaponStats::get_##NAME); \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &WeaponStats::set_##NAME); \
	ADD_PROPERTY(PropertyInfo(VARIANT, #NAME), "set_" #NAME, "get_" #NAME);
	PROP(rounds_per_minute, Variant::FLOAT)
	PROP(pellets, Variant::INT)
	PROP(pellet_damage_scale, Variant::FLOAT)
	PROP(spread_degrees, Variant::FLOAT)
	PROP(penetration, Variant::INT)
	PROP(knockback, Variant::FLOAT)
	PROP(stagger, Variant::FLOAT)
	PROP(noise_radius, Variant::FLOAT)
	PROP(magazine_size, Variant::INT)
	PROP(reload_seconds, Variant::FLOAT)
#undef PROP
	ClassDB::bind_method(D_METHOD("fire_interval"), &WeaponStats::fire_interval);
	ClassDB::bind_method(D_METHOD("damage_at", "distance"), &WeaponStats::damage_at);
	ClassDB::bind_method(D_METHOD("make_hit", "distance", "point", "surface_normal", "direction", "from"), &WeaponStats::make_hit, DEFVAL(Variant()));
}

double WeaponStats::fire_interval() const {
	return 60.0 / std::fmax(rounds_per_minute, 1.0);
}

double WeaponStats::damage_at(double p_distance) const {
	if (p_distance <= falloff_start || weapon_range <= falloff_start) {
		return damage;
	}
	const double t = CLAMP((p_distance - falloff_start) / (weapon_range - falloff_start), 0.0, 1.0);
	return damage * (1.0 + (falloff_scale - 1.0) * t);
}

Ref<DamageInfo> WeaponStats::make_hit(double p_distance, const Vector3 &p_point, const Vector3 &p_surface_normal, const Vector3 &p_direction, Object *p_from) const {
	const double scale = pellets > 1 ? pellet_damage_scale : 1.0;
	Ref<DamageInfo> info = DamageInfo::make(damage_at(p_distance) * scale, damage_type, p_from);
	info->at(p_point, p_surface_normal, p_direction);
	return info->pushing(knockback, stagger);
}

// ---------------------------------------------------------------------------------------------------------
// GripArea

void GripArea::_bind_methods() {
	BIND_ENUM_CONSTANT(SPHERE);
	BIND_ENUM_CONSTANT(CAPSULE);
	BIND_ENUM_CONSTANT(BOX);
	ClassDB::bind_method(D_METHOD("get_kind"), &GripArea::get_kind);
	ClassDB::bind_method(D_METHOD("set_kind", "value"), &GripArea::set_kind);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "kind", PROPERTY_HINT_ENUM, "Sphere,Capsule,Box"), "set_kind", "get_kind");
#define PROP(NAME, VARIANT) \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &GripArea::get_##NAME); \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &GripArea::set_##NAME); \
	ADD_PROPERTY(PropertyInfo(VARIANT, #NAME), "set_" #NAME, "get_" #NAME);
	PROP(transform, Variant::TRANSFORM3D)
	PROP(radius, Variant::FLOAT)
	PROP(height, Variant::FLOAT)
	PROP(size, Variant::VECTOR3)
	PROP(touch_reach, Variant::FLOAT)
	PROP(palm_room, Variant::FLOAT)
	PROP(hand_shift, Variant::FLOAT)
	PROP(fingers_close, Variant::BOOL)
#undef PROP
	ClassDB::bind_method(D_METHOD("center"), &GripArea::center);
	ClassDB::bind_method(D_METHOD("axis"), &GripArea::axis);
	ClassDB::bind_method(D_METHOD("down"), &GripArea::down);
	ClassDB::bind_method(D_METHOD("thickness"), &GripArea::thickness);
	ClassDB::bind_method(D_METHOD("half_length"), &GripArea::half_length);
	ClassDB::bind_method(D_METHOD("distance", "point"), &GripArea::distance);
	ClassDB::bind_method(D_METHOD("to_shape"), &GripArea::to_shape);
	ClassDB::bind_method(D_METHOD("from_shape", "shape"), &GripArea::from_shape);
}

Vector3 GripArea::center() const { return transform.origin; }

Vector3 GripArea::axis() const {
	return kind == SPHERE ? Vector3() : transform.basis.get_column(1).normalized();
}

Vector3 GripArea::down() const { return transform.basis.get_column(2).normalized(); }

double GripArea::thickness() const {
	if (kind == BOX) {
		return ((double)size.x + (double)size.z) * 0.25;
	}
	return radius;
}

double GripArea::half_length() const {
	if (kind == CAPSULE) {
		return std::fmax(height * 0.5 - radius, 0.0);
	}
	if (kind == BOX) {
		return (double)size.y * 0.5;
	}
	return 0.0;
}

double GripArea::distance(const Vector3 &p_point) const {
	const Vector3 local = transform.affine_inverse().xform(p_point);
	if (kind == SPHERE) {
		return (double)local.length() - radius;
	}
	if (kind == CAPSULE) {
		const double along = CLAMP((double)local.y, -half_length(), half_length());
		return (double)local.distance_to(Vector3(0.0f, (real_t)along, 0.0f)) - radius;
	}
	const Vector3 q = local.abs() - size * 0.5f;
	return (double)Vector3(std::fmax(q.x, 0.0f), std::fmax(q.y, 0.0f), std::fmax(q.z, 0.0f)).length() + std::fmin(std::fmax(q.x, std::fmax(q.y, q.z)), 0.0f);
}

Ref<Shape3D> GripArea::to_shape() const {
	if (kind == SPHERE) {
		Ref<SphereShape3D> sphere;
		sphere.instantiate();
		sphere->set_radius((real_t)radius);
		return sphere;
	}
	if (kind == BOX) {
		Ref<BoxShape3D> box;
		box.instantiate();
		box->set_size(size);
		return box;
	}
	Ref<CapsuleShape3D> capsule;
	capsule.instantiate();
	capsule->set_radius((real_t)radius);
	capsule->set_height((real_t)std::fmax(height, radius * 2.0));
	return capsule;
}

void GripArea::from_shape(const Ref<Shape3D> &p_shape) {
	if (Ref<SphereShape3D> sphere = p_shape; sphere.is_valid()) {
		kind = SPHERE;
		radius = sphere->get_radius();
	} else if (Ref<BoxShape3D> box = p_shape; box.is_valid()) {
		kind = BOX;
		size = box->get_size();
	} else if (Ref<CapsuleShape3D> capsule = p_shape; capsule.is_valid()) {
		kind = CAPSULE;
		radius = capsule->get_radius();
		height = capsule->get_height();
	}
}

// ---------------------------------------------------------------------------------------------------------
// Item

void Item::_bind_methods() {
	BIND_ENUM_CONSTANT(CONSUMABLE);
	BIND_ENUM_CONSTANT(KEY);
	BIND_ENUM_CONSTANT(AMMO);
	BIND_ENUM_CONSTANT(WEAPON);
	BIND_ENUM_CONSTANT(MISC);
#define PROP_T(NAME, GETSET_TYPE, INFO) \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &Item::get_##NAME); \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &Item::set_##NAME); \
	ADD_PROPERTY(INFO, "set_" #NAME, "get_" #NAME);
#define PROP(NAME, VARIANT) PROP_T(NAME, 0, PropertyInfo(VARIANT, #NAME))
	PROP(id, Variant::STRING_NAME)
	PROP(display_name, Variant::STRING)
	PROP_T(description, 0, PropertyInfo(Variant::STRING, "description", PROPERTY_HINT_MULTILINE_TEXT))
	PROP_T(kind, 0, PropertyInfo(Variant::INT, "kind", PROPERTY_HINT_ENUM, "Consumable,Key,Ammo,Weapon,Misc"))
	PROP(max_stack, Variant::INT)
	PROP_T(icon, 0, PropertyInfo(Variant::OBJECT, "icon", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"))
	PROP(heal_amount, Variant::INT)
	ADD_GROUP("World Pickup", "world_");
	PROP_T(world_scene, 0, PropertyInfo(Variant::OBJECT, "world_scene", PROPERTY_HINT_RESOURCE_TYPE, "PackedScene"))
	PROP(world_scale, Variant::FLOAT)
	PROP(world_rotation_degrees, Variant::VECTOR3)
	PROP(world_offset, Variant::VECTOR3)
	ADD_GROUP("Held Visual", "held_");
	PROP(held_bone, Variant::STRING_NAME)
	PROP(held_scale, Variant::FLOAT)
	PROP(held_two_handed, Variant::BOOL)
	PROP(held_position, Variant::VECTOR3)
	PROP(held_rotation_degrees, Variant::VECTOR3)
	PROP_T(held_fit, 0, PropertyInfo(Variant::INT, "held_fit", PROPERTY_HINT_ENUM, "manual,firearm,staff,palm"))
	ADD_GROUP("Grip", "grip_");
	PROP_T(grip_area, 0, PropertyInfo(Variant::OBJECT, "grip_area", PROPERTY_HINT_RESOURCE_TYPE, "GripArea"))
	PROP(grip_closure, Variant::FLOAT)
	PROP(grip_hull_inside, Variant::BOOL)
	PROP(grip_tilt_degrees, Variant::FLOAT)
	ADD_GROUP("Carry", "carry_");
	PROP_T(carry_pose, 0, PropertyInfo(Variant::INT, "carry_pose", PROPERTY_HINT_ENUM, "chest,side,stick"))
	ADD_GROUP("Melee Combat", "melee_");
	PROP(melee_damage, Variant::FLOAT)
	PROP_T(weapon_stats, 0, PropertyInfo(Variant::OBJECT, "weapon_stats", PROPERTY_HINT_RESOURCE_TYPE, "WeaponStats"))
	PROP(melee_range, Variant::FLOAT)
#undef PROP
#undef PROP_T
	ClassDB::bind_method(D_METHOD("grip_hand_point"), &Item::grip_hand_point);
	ClassDB::bind_method(D_METHOD("grip_point"), &Item::grip_point);
	ClassDB::bind_method(D_METHOD("grip_axis_dir"), &Item::grip_axis_dir);
	ClassDB::bind_method(D_METHOD("grip_down_dir"), &Item::grip_down_dir);
	ClassDB::bind_method(D_METHOD("grip_thickness"), &Item::grip_thickness);
	ClassDB::bind_method(D_METHOD("grip_half_len"), &Item::grip_half_len);
	ClassDB::bind_method(D_METHOD("grip_palm_room"), &Item::grip_palm_room);
	ClassDB::bind_method(D_METHOD("has_finger_grip"), &Item::has_finger_grip);
}

Vector3 Item::grip_hand_point() const {
	if (grip_area.is_null()) {
		return grip_point();
	}
	return grip_point() + grip_area->down() * (real_t)grip_area->hand_shift;
}

Vector3 Item::grip_point() const { return grip_area.is_valid() ? grip_area->center() : Vector3(); }
Vector3 Item::grip_axis_dir() const { return grip_area.is_valid() ? grip_area->axis() : Vector3(); }
Vector3 Item::grip_down_dir() const { return grip_area.is_valid() ? grip_area->down() : Vector3(0, -1, 0); }
double Item::grip_thickness() const { return grip_area.is_valid() ? grip_area->thickness() * held_scale : 0.0; }
double Item::grip_half_len() const { return grip_area.is_valid() ? grip_area->half_length() * held_scale : 0.0; }
double Item::grip_palm_room() const { return grip_area.is_valid() ? grip_area->palm_room : 0.0; }
bool Item::has_finger_grip() const { return grip_area.is_valid() && grip_area->fingers_close && grip_area->thickness() > 0.0; }

// ---------------------------------------------------------------------------------------------------------
// Health

void Health::_bind_methods() {
	ADD_SIGNAL(MethodInfo("changed", PropertyInfo(Variant::FLOAT, "current"), PropertyInfo(Variant::FLOAT, "max_value")));
	ADD_SIGNAL(MethodInfo("damaged", PropertyInfo(Variant::FLOAT, "amount")));
	ADD_SIGNAL(MethodInfo("hit", PropertyInfo(Variant::OBJECT, "info"), PropertyInfo(Variant::FLOAT, "applied")));
	ADD_SIGNAL(MethodInfo("died"));
#define PROP(NAME, VARIANT) \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &Health::get_##NAME); \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &Health::set_##NAME); \
	ADD_PROPERTY(PropertyInfo(VARIANT, #NAME), "set_" #NAME, "get_" #NAME);
	PROP(max_health, Variant::FLOAT)
	ADD_GROUP("Hit rules", "");
	PROP(resistances, Variant::DICTIONARY)
	PROP(armor, Variant::FLOAT)
	PROP(head_multiplier, Variant::FLOAT)
	PROP(limb_multiplier, Variant::FLOAT)
	PROP(head_height, Variant::FLOAT)
	PROP(limb_height, Variant::FLOAT)
#undef PROP
	ClassDB::bind_method(D_METHOD("get_current"), &Health::get_current);
	ClassDB::bind_method(D_METHOD("set_current", "value"), &Health::set_current);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "current", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_current", "get_current");
	ClassDB::bind_method(D_METHOD("get_last_hit"), &Health::get_last_hit);
	ClassDB::bind_method(D_METHOD("set_last_hit", "value"), &Health::set_last_hit);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "last_hit", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE, "DamageInfo"), "set_last_hit", "get_last_hit");
	ClassDB::bind_method(D_METHOD("is_dead"), &Health::is_dead);
	ClassDB::bind_method(D_METHOD("apply_damage", "amount"), &Health::apply_damage);
	ClassDB::bind_method(D_METHOD("zone_for_point", "point"), &Health::zone_for_point);
	ClassDB::bind_method(D_METHOD("damage_for", "info"), &Health::damage_for);
	ClassDB::bind_method(D_METHOD("apply_hit", "info"), &Health::apply_hit);
	ClassDB::bind_method(D_METHOD("heal", "amount"), &Health::heal);
}

void Health::_ready() {
	current = max_health;
}

double Health::apply_damage(double p_amount) {
	if (is_dead() || p_amount <= 0.0) {
		return 0.0;
	}
	const double applied = std::fmin(p_amount, current);
	current -= applied;
	emit_signal("damaged", applied);
	emit_signal("changed", current, max_health);
	if (current == 0.0) {
		emit_signal("died");
	}
	return applied;
}

int Health::zone_for_point(const Vector3 &p_point) const {
	Node3D *body = Object::cast_to<Node3D>(get_parent());
	if (body == nullptr) {
		return DamageInfo::BODY;
	}
	const double height = (double)p_point.y - (double)body->get_global_position().y;
	if (height >= head_height) {
		return DamageInfo::HEAD;
	}
	if (height <= limb_height) {
		return DamageInfo::LIMB;
	}
	return DamageInfo::BODY;
}

double Health::damage_for(const Ref<DamageInfo> &p_info) const {
	double zone_scale = 1.0;
	if (p_info->zone == DamageInfo::HEAD) {
		zone_scale = head_multiplier;
	} else if (p_info->zone == DamageInfo::LIMB) {
		zone_scale = limb_multiplier;
	}
	const double resistance = (double)resistances.get(p_info->type, 1.0);
	if (resistance <= 0.0) {
		return 0.0;
	}
	return std::fmax(p_info->amount * zone_scale * resistance - armor, 1.0);
}

double Health::apply_hit(const Ref<DamageInfo> &p_info) {
	if (is_dead() || p_info.is_null() || p_info->amount <= 0.0) {
		return 0.0;
	}
	if (p_info->position != Vector3() && p_info->zone == DamageInfo::BODY) {
		p_info->zone = zone_for_point(p_info->position);
	}
	last_hit = p_info;
	const double applied = apply_damage(damage_for(p_info));
	emit_signal("hit", p_info, applied);
	return applied;
}

double Health::heal(double p_amount) {
	if (is_dead()) {
		return 0.0;
	}
	const double restored = std::fmin(p_amount, max_health - current);
	if (restored > 0.0) {
		current += restored;
		emit_signal("changed", current, max_health);
	}
	return restored;
}

// ---------------------------------------------------------------------------------------------------------
// Inventory

void Inventory::_bind_methods() {
	ADD_SIGNAL(MethodInfo("changed"));
	ClassDB::bind_method(D_METHOD("get_capacity"), &Inventory::get_capacity);
	ClassDB::bind_method(D_METHOD("set_capacity", "value"), &Inventory::set_capacity);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "capacity"), "set_capacity", "get_capacity");
	ClassDB::bind_method(D_METHOD("get_slots"), &Inventory::get_slots);
	ClassDB::bind_method(D_METHOD("set_slots", "value"), &Inventory::set_slots);
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "slots", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_slots", "get_slots");
	ClassDB::bind_method(D_METHOD("add_item", "item", "count"), &Inventory::add_item, DEFVAL(1));
	ClassDB::bind_method(D_METHOD("count_of", "item"), &Inventory::count_of);
	ClassDB::bind_method(D_METHOD("remove_item", "item", "count"), &Inventory::remove_item, DEFVAL(1));
	ClassDB::bind_method(D_METHOD("remove_at", "index", "count"), &Inventory::remove_at, DEFVAL(1));
}

void Inventory::_ready() {
	slots.resize(capacity);
	for (int i = 0; i < capacity; i++) {
		slots[i] = Dictionary();
	}
}

namespace {
bool slot_holds(const Dictionary &p_slot, const Ref<Item> &p_item) {
	if (p_slot.is_empty()) {
		return false;
	}
	return (Object *)p_slot["item"] == (Object *)p_item.ptr();
}
} // namespace

// Returns how many did NOT fit (0 = everything was added).
int Inventory::add_item(const Ref<Item> &p_item, int p_count) {
	int remaining = p_count;
	for (int i = 0; i < slots.size(); i++) {
		Dictionary slot = slots[i];
		if (slot_holds(slot, p_item)) {
			const int space = p_item->max_stack - (int)slot["count"];
			if (space > 0) {
				const int moved = std::min(space, remaining);
				slot["count"] = (int)slot["count"] + moved;
				remaining -= moved;
				if (remaining == 0) {
					break;
				}
			}
		}
	}
	if (remaining > 0) {
		for (int i = 0; i < slots.size(); i++) {
			if (Dictionary(slots[i]).is_empty()) {
				const int moved = std::min(p_item->max_stack, remaining);
				Dictionary slot;
				slot["item"] = p_item;
				slot["count"] = moved;
				slots[i] = slot;
				remaining -= moved;
				if (remaining == 0) {
					break;
				}
			}
		}
	}
	if (remaining != p_count) {
		emit_signal("changed");
	}
	return remaining;
}

int Inventory::count_of(const Ref<Item> &p_item) const {
	int total = 0;
	for (int i = 0; i < slots.size(); i++) {
		const Dictionary slot = slots[i];
		if (slot_holds(slot, p_item)) {
			total += (int)slot["count"];
		}
	}
	return total;
}

void Inventory::remove_item(const Ref<Item> &p_item, int p_count) {
	int remaining = p_count;
	for (int i = 0; i < slots.size(); i++) {
		if (remaining == 0) {
			break;
		}
		Dictionary slot = slots[i];
		if (slot_holds(slot, p_item)) {
			const int taken = std::min((int)slot["count"], remaining);
			slot["count"] = (int)slot["count"] - taken;
			remaining -= taken;
			if ((int)slot["count"] == 0) {
				slots[i] = Dictionary();
			}
		}
	}
	emit_signal("changed");
}

void Inventory::remove_at(int p_index, int p_count) {
	Dictionary slot = slots[p_index];
	if (slot.is_empty()) {
		return;
	}
	slot["count"] = (int)slot["count"] - p_count;
	if ((int)slot["count"] <= 0) {
		slots[p_index] = Dictionary();
	}
	emit_signal("changed");
}

// ---------------------------------------------------------------------------------------------------------
// ItemPickup

void ItemPickup::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_item"), &ItemPickup::get_item);
	ClassDB::bind_method(D_METHOD("set_item", "value"), &ItemPickup::set_item);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "item", PROPERTY_HINT_RESOURCE_TYPE, "Item"), "set_item", "get_item");
	ClassDB::bind_method(D_METHOD("get_count"), &ItemPickup::get_count);
	ClassDB::bind_method(D_METHOD("set_count", "value"), &ItemPickup::set_count);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "count"), "set_count", "get_count");
	ClassDB::bind_method(D_METHOD("_load_item_visual"), &ItemPickup::_load_item_visual);
	ClassDB::bind_method(D_METHOD("_on_interactable_interacted", "player"), &ItemPickup::_on_interactable_interacted);
	ClassDB::bind_method(D_METHOD("_auto_equip_if_empty_handed", "player"), &ItemPickup::_auto_equip_if_empty_handed);
}

void ItemPickup::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	interactable = get_node_or_null("Interactable");
	visual_anchor = Object::cast_to<Node3D>(get_node_or_null("VisualAnchor"));
	fallback_mesh = Object::cast_to<Node3D>(get_node_or_null("VisualAnchor/FallbackMesh"));
	if (item.is_valid() && interactable != nullptr) {
		interactable->set("prompt", String("Take ") + item->display_name);
		_load_item_visual();
	}
}

void ItemPickup::_load_item_visual() {
	if (item.is_null() || item->world_scene.is_null() || visual_anchor == nullptr) {
		return;
	}
	Node3D *instance = Object::cast_to<Node3D>(item->world_scene->instantiate());
	if (instance == nullptr) {
		return;
	}
	if (fallback_mesh != nullptr) {
		fallback_mesh->hide();
	}
	visual_anchor->add_child(instance);
	instance->set_scale(Vector3(1, 1, 1) * (real_t)item->world_scale);
	instance->set_rotation_degrees(item->world_rotation_degrees);
	instance->set_position(item->world_offset);
}

void ItemPickup::_on_interactable_interacted(Node3D *p_player) {
	if (p_player == nullptr || item.is_null()) {
		return;
	}
	Object *hands = Object::cast_to<Object>((Object *)p_player->get("item_hands"));
	if (hands != nullptr && hands->has_method("pick_up") && (bool)hands->call("pick_up", this)) { // (the hand reaches for it first; the hands put it in the inventory at the grab)
		return;
	}
	Inventory *inventory = Object::cast_to<Inventory>(p_player->get_node_or_null("Inventory"));
	if (inventory == nullptr) {
		return;
	}
	Node *hud = get_tree()->get_first_node_in_group("hud");
	const int leftover = inventory->add_item(item, count);
	if (leftover == 0) {
		if (hud != nullptr) {
			const String label = count == 1 ? item->display_name : item->display_name + String::utf8(" \xC3\x97") + String::num_int64(count);
			hud->call("toast", String("Picked up ") + label);
		}
		_auto_equip_if_empty_handed(p_player);
		queue_free();
	} else {
		count = leftover;
		if (hud != nullptr) {
			hud->call("toast", "Inventory full");
		}
	}
}

// Picking up a weapon while nothing is equipped equips it immediately, instead of leaving the player to open the inventory and equip it manually.
void ItemPickup::_auto_equip_if_empty_handed(Node3D *p_player) {
	if (p_player == nullptr || !p_player->has_method("toggle_equip_item")) {
		return;
	}
	if (item->kind == Item::WEAPON && ((Variant)p_player->get("equipped_item")).get_type() == Variant::NIL) {
		p_player->call("toggle_equip_item", item);
	}
}

// ---------------------------------------------------------------------------------------------------------
// MeleeWeapon

static const uint32_t DAMAGEABLE_MASK = 1u << 2;

void MeleeWeapon::_bind_methods() {
#define PROP(NAME, VARIANT) \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &MeleeWeapon::get_##NAME); \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &MeleeWeapon::set_##NAME); \
	ADD_PROPERTY(PropertyInfo(VARIANT, #NAME), "set_" #NAME, "get_" #NAME);
	PROP(hit_radius, Variant::FLOAT)
	PROP(default_knockback, Variant::FLOAT)
	PROP(default_stagger, Variant::FLOAT)
	PROP(hit_noise_radius, Variant::FLOAT)
#undef PROP
	ClassDB::bind_method(D_METHOD("attack", "camera", "damage", "attack_range"), &MeleeWeapon::attack);
	ClassDB::bind_method(D_METHOD("attack_from", "world", "origin", "forward", "damage", "attack_range", "damage_type", "source", "stats"), &MeleeWeapon::attack_from, DEFVAL(DamageInfo::BLUNT), DEFVAL(Variant()), DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("_spawn_hit_effect", "world", "origin", "target"), &MeleeWeapon::_spawn_hit_effect);
}

bool MeleeWeapon::attack(Camera3D *p_camera, double p_damage, double p_range) {
	return attack_from(p_camera->get_world_3d(), p_camera->get_global_position(), -p_camera->get_global_transform().basis.get_column(2), p_damage, p_range);
}

// The same query from an explicit `origin` along `forward`: the player aims a swing from a steady point (the chest) along where it looks, not from the animated head.
bool MeleeWeapon::attack_from(const Ref<World3D> &p_world, const Vector3 &p_origin, const Vector3 &p_forward, double p_damage, double p_range, int p_damage_type, Object *p_source, const Ref<WeaponStats> &p_stats) {
	if (p_damage <= 0.0 || p_range <= 0.0 || p_world.is_null()) {
		return false;
	}
	Ref<CapsuleShape3D> shape;
	shape.instantiate();
	shape->set_radius((real_t)hit_radius);
	shape->set_height((real_t)(p_range + hit_radius * 2.0));
	Ref<PhysicsShapeQueryParameters3D> query;
	query.instantiate();
	query->set_shape(shape);
	query->set_transform(Transform3D(Basis(Quaternion(Vector3(0, 1, 0), p_forward)), p_origin + p_forward * (real_t)(p_range * 0.5)));
	query->set_collision_mask(DAMAGEABLE_MASK);
	query->set_collide_with_areas(false);
	query->set_collide_with_bodies(true);
	const TypedArray<Dictionary> hits = p_world->get_direct_space_state()->intersect_shape(query, 8);
	Node3D *nearest = nullptr;
	double nearest_distance = INFINITY;
	for (int i = 0; i < hits.size(); i++) {
		const Dictionary hit = hits[i];
		Node3D *collider = Object::cast_to<Node3D>((Object *)hit.get("collider", Variant()));
		if (collider == nullptr) {
			continue;
		}
		const double distance = (double)p_origin.distance_squared_to(collider->get_global_position());
		if (distance < nearest_distance) {
			nearest = collider;
			nearest_distance = distance;
		}
	}
	if (nearest == nullptr) {
		return false;
	}
	Health *health = Object::cast_to<Health>(nearest->get_node_or_null("Health"));
	if (health == nullptr || health->is_dead()) {
		return false;
	}
	Object *source = p_source != nullptr ? p_source : get_parent();
	Ref<DamageInfo> info = DamageInfo::make(p_damage, p_damage_type, source);
	info->at(nearest->get_global_position() + Vector3(0, 1, 0) * 0.9f, -p_forward, p_forward);
	info->pushing(default_knockback, default_stagger);
	// the weapon's own numbers: its damage type, how hard it pushes and how loud it is
	if (p_stats.is_valid()) {
		info->type = p_stats->damage_type;
		info->pushing(p_stats->knockback, p_stats->stagger);
	}
	const Vector3 struck = _spawn_hit_effect(p_world, p_origin, nearest);
	if (struck != Vector3()) {
		info->position = struck;
	}
	if (health->apply_hit(info) <= 0.0) {
		return false;
	}
	EnemyNoise::emit(get_tree(), p_origin, p_stats.is_valid() ? p_stats->noise_radius : hit_noise_radius, info->get_source());
	return true;
}

// Spawns the hit effect and returns the world point it struck (Vector3.ZERO when the ray missed the target's collider).
Vector3 MeleeWeapon::_spawn_hit_effect(const Ref<World3D> &p_world, const Vector3 &p_origin, Node3D *p_target) {
	const Vector3 target_point = p_target->get_global_position() + Vector3(0, 1, 0) * 0.9f;
	Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(p_origin, target_point, DAMAGEABLE_MASK);
	const Dictionary hit = p_world->get_direct_space_state()->intersect_ray(query);
	Vector3 hit_position = target_point;
	Vector3 hit_normal = (p_origin - target_point).normalized();
	const bool on_target = !hit.is_empty() && (Object *)hit.get("collider", Variant()) == (Object *)p_target;
	if (on_target) {
		hit_position = hit["position"];
		hit_normal = hit["normal"];
	}
	DamageHitEffect::spawn(get_tree()->get_current_scene(), hit_position, hit_normal);
	return on_target ? hit_position : Vector3();
}

// ---------------------------------------------------------------------------------------------------------
// Interactable

void Interactable::_bind_methods() {
	ADD_SIGNAL(MethodInfo("interacted", PropertyInfo(Variant::OBJECT, "player", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT, "Node3D")));
	ClassDB::bind_method(D_METHOD("get_prompt"), &Interactable::get_prompt);
	ClassDB::bind_method(D_METHOD("set_prompt", "value"), &Interactable::set_prompt);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "prompt"), "set_prompt", "get_prompt");
	ClassDB::bind_method(D_METHOD("get_enabled"), &Interactable::get_enabled);
	ClassDB::bind_method(D_METHOD("set_enabled", "value"), &Interactable::set_enabled);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "get_enabled");
	ClassDB::bind_method(D_METHOD("get_animation_name"), &Interactable::get_animation_name);
	ClassDB::bind_method(D_METHOD("set_animation_name", "value"), &Interactable::set_animation_name);
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "animation_name"), "set_animation_name", "get_animation_name");
	ClassDB::bind_method(D_METHOD("interact", "player"), &Interactable::interact);
}

void Interactable::interact(Node3D *p_player) {
	if (enabled) {
		emit_signal("interacted", p_player);
	}
}

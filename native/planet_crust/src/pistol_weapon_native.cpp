#include "pistol_weapon_native.h"
#include "game_items_native.h"

#include <godot_cpp/classes/base_material3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/callback_tweener.hpp>
#include <godot_cpp/classes/interval_tweener.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/tween.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include "components_native.h"

#include <cmath>

using namespace godot;

namespace {

constexpr int HIT_MASK = 0b101; // World (1) + damageable actors (4); bullets ignore the player and trigger areas.
constexpr double HOLE_LIFETIME = 20.0;

double lerp_d(double a, double b, double t) { return a + (b - a) * t; }

} // namespace

void PistolWeapon::_bind_methods() {
	ADD_SIGNAL(MethodInfo("fired"));
	ADD_SIGNAL(MethodInfo("ammo_changed", PropertyInfo(Variant::INT, "magazine"), PropertyInfo(Variant::INT, "reserve")));

	ClassDB::bind_method(D_METHOD("get_weapon_item"), &PistolWeapon::get_weapon_item);
	ClassDB::bind_method(D_METHOD("set_weapon_item", "value"), &PistolWeapon::set_weapon_item);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "weapon_item", PROPERTY_HINT_RESOURCE_TYPE, "Item"), "set_weapon_item", "get_weapon_item");
	ClassDB::bind_method(D_METHOD("get_ammo_item"), &PistolWeapon::get_ammo_item);
	ClassDB::bind_method(D_METHOD("set_ammo_item", "value"), &PistolWeapon::set_ammo_item);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "ammo_item", PROPERTY_HINT_RESOURCE_TYPE, "Item"), "set_ammo_item", "get_ammo_item");
	ClassDB::bind_method(D_METHOD("get_damage"), &PistolWeapon::get_damage);
	ClassDB::bind_method(D_METHOD("set_damage", "value"), &PistolWeapon::set_damage);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "damage"), "set_damage", "get_damage");
	ClassDB::bind_method(D_METHOD("get_stats"), &PistolWeapon::get_stats);
	ClassDB::bind_method(D_METHOD("set_stats", "value"), &PistolWeapon::set_stats);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "stats", PROPERTY_HINT_RESOURCE_TYPE, "WeaponStats"), "set_stats", "get_stats");
	ClassDB::bind_method(D_METHOD("get_noise_radius"), &PistolWeapon::get_noise_radius);
	ClassDB::bind_method(D_METHOD("set_noise_radius", "value"), &PistolWeapon::set_noise_radius);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "noise_radius"), "set_noise_radius", "get_noise_radius");
	ClassDB::bind_method(D_METHOD("get_fire_range"), &PistolWeapon::get_fire_range);
	ClassDB::bind_method(D_METHOD("set_fire_range", "value"), &PistolWeapon::set_fire_range);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fire_range"), "set_fire_range", "get_fire_range");
	ClassDB::bind_method(D_METHOD("get_magazine_size"), &PistolWeapon::get_magazine_size);
	ClassDB::bind_method(D_METHOD("set_magazine_size", "value"), &PistolWeapon::set_magazine_size);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "magazine_size"), "set_magazine_size", "get_magazine_size");
	ClassDB::bind_method(D_METHOD("get_fire_interval"), &PistolWeapon::get_fire_interval);
	ClassDB::bind_method(D_METHOD("set_fire_interval", "value"), &PistolWeapon::set_fire_interval);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fire_interval"), "set_fire_interval", "get_fire_interval");
	ClassDB::bind_method(D_METHOD("get_automatic"), &PistolWeapon::get_automatic);
	ClassDB::bind_method(D_METHOD("set_automatic", "value"), &PistolWeapon::set_automatic);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "automatic"), "set_automatic", "get_automatic");
	ClassDB::bind_method(D_METHOD("get_spread_degrees"), &PistolWeapon::get_spread_degrees);
	ClassDB::bind_method(D_METHOD("set_spread_degrees", "value"), &PistolWeapon::set_spread_degrees);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "spread_degrees"), "set_spread_degrees", "get_spread_degrees");
	ClassDB::bind_method(D_METHOD("get_recoil_pitch"), &PistolWeapon::get_recoil_pitch);
	ClassDB::bind_method(D_METHOD("set_recoil_pitch", "value"), &PistolWeapon::set_recoil_pitch);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "recoil_pitch"), "set_recoil_pitch", "get_recoil_pitch");
	ClassDB::bind_method(D_METHOD("get_reload_time"), &PistolWeapon::get_reload_time);
	ClassDB::bind_method(D_METHOD("set_reload_time", "value"), &PistolWeapon::set_reload_time);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "reload_time"), "set_reload_time", "get_reload_time");
	ClassDB::bind_method(D_METHOD("get_aim_fov"), &PistolWeapon::get_aim_fov);
	ClassDB::bind_method(D_METHOD("set_aim_fov", "value"), &PistolWeapon::set_aim_fov);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "aim_fov"), "set_aim_fov", "get_aim_fov");
	ClassDB::bind_method(D_METHOD("get_hip_position"), &PistolWeapon::get_hip_position);
	ClassDB::bind_method(D_METHOD("set_hip_position", "value"), &PistolWeapon::set_hip_position);
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "hip_position"), "set_hip_position", "get_hip_position");
	ClassDB::bind_method(D_METHOD("get_aim_position"), &PistolWeapon::get_aim_position);
	ClassDB::bind_method(D_METHOD("set_aim_position", "value"), &PistolWeapon::set_aim_position);
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "aim_position"), "set_aim_position", "get_aim_position");
	ClassDB::bind_method(D_METHOD("get_equipped"), &PistolWeapon::get_equipped);
	ClassDB::bind_method(D_METHOD("set_equipped", "value"), &PistolWeapon::set_equipped);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "equipped", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_equipped", "get_equipped");
	ClassDB::bind_method(D_METHOD("get_magazine"), &PistolWeapon::get_magazine);
	ClassDB::bind_method(D_METHOD("set_magazine", "value"), &PistolWeapon::set_magazine);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "magazine", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_magazine", "get_magazine");

	ClassDB::bind_method(D_METHOD("setup", "inventory"), &PistolWeapon::setup);
	ClassDB::bind_method(D_METHOD("reserve"), &PistolWeapon::reserve);
	ClassDB::bind_method(D_METHOD("_emit_ammo"), &PistolWeapon::_emit_ammo);
}

void PistolWeapon::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	set_process(true);
	camera = Object::cast_to<Camera3D>(get_parent());
	muzzle_flash = Object::cast_to<OmniLight3D>(get_node_or_null("MuzzleFlash"));
	fire_sound = Object::cast_to<AudioStreamPlayer>(get_node_or_null("FireSound"));
	dry_sound = Object::cast_to<AudioStreamPlayer>(get_node_or_null("DrySound"));
	reload_sound = Object::cast_to<AudioStreamPlayer>(get_node_or_null("ReloadSound"));
	_base_fov = _chosen_fov(camera != nullptr ? (double)camera->get_fov() : 75.0);
	set_visible(false);
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_albedo(Color(0.04f, 0.04f, 0.045f));
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	_hole_mesh.instantiate();
	_hole_mesh->set_size(Vector2(0.06f, 0.06f));
	_hole_mesh->set_material(material);
}

// Called by the player in _ready. The inventory is the source of truth for reserve ammo, so any pickup/drop refreshes the HUD counter too.
void PistolWeapon::setup(Object *p_inventory) {
	_inventory_id = p_inventory != nullptr ? p_inventory->get_instance_id() : 0;
	if (p_inventory != nullptr) {
		p_inventory->connect("changed", Callable(this, "_emit_ammo"));
	}
}

void PistolWeapon::set_equipped(bool p_value) {
	if (equipped == p_value) {
		return;
	}
	equipped = p_value;
	set_visible(p_value);
	if (!p_value && camera != nullptr) {
		camera->set_fov((real_t)_base_fov);
	}
	_emit_ammo();
}

int PistolWeapon::reserve() const {
	Object *inventory = _inventory_id != 0 ? ObjectDB::get_instance(_inventory_id) : nullptr;
	if (inventory == nullptr || ammo_item.is_null()) {
		return 0;
	}
	return (int)inventory->call("count_of", ammo_item);
}

// The field of view the player chose in the graphics settings (the scene's own when there is no such service).
double PistolWeapon::_chosen_fov(double p_fallback) {
	Node *settings = get_node_or_null("/root/GraphicsSettings");
	return settings != nullptr ? (double)settings->call("get_graphics_value", "fov") : p_fallback;
}

void PistolWeapon::_process(double p_delta) {
	if (camera == nullptr) {
		return;
	}
	_base_fov = _chosen_fov(_base_fov);
	_cooldown = std::fmax(_cooldown - p_delta, 0.0);
	if (_flash_left > 0.0) {
		_flash_left -= p_delta;
		if (_flash_left <= 0.0 && muzzle_flash != nullptr) {
			muzzle_flash->set_visible(false);
		}
	}
	set_visible(equipped && camera->is_current()); // (the viewmodel is the first-person view: in the third-person view the model in the character's hand is what is seen)
	if (!equipped) {
		return;
	}
	Input *input = Input::get_singleton();
	if (automatic ? input->is_action_pressed("fire") : input->is_action_just_pressed("fire")) {
		_try_fire();
	} else if (input->is_action_just_pressed("reload")) {
		_try_reload();
	}
	const bool aiming = input->is_action_pressed("aim");
	set_position(get_position().lerp(aiming ? aim_position : hip_position, (real_t)(12.0 * p_delta)));
	camera->set_fov((real_t)lerp_d((double)camera->get_fov(), aiming ? aim_fov : _base_fov, 10.0 * p_delta));
}

void PistolWeapon::_try_fire() {
	if (_cooldown > 0.0) {
		return;
	}
	if (magazine == 0) {
		if (dry_sound != nullptr) {
			dry_sound->play();
		}
		_cooldown = 0.3;
		return;
	}
	magazine -= 1;
	_cooldown = stats.is_valid() ? (double)stats->call("fire_interval") : fire_interval;
	if (fire_sound != nullptr) {
		fire_sound->play();
	}
	if (muzzle_flash != nullptr) {
		muzzle_flash->set_visible(true);
	}
	_flash_left = 0.05;
	emit_signal("fired");
	_emit_ammo();
	_hitscan();
}

void PistolWeapon::_try_reload() {
	if (_cooldown > 0.0 || magazine >= magazine_size) {
		return;
	}
	const int available = reserve();
	if (available == 0) {
		Node *hud = get_tree()->get_first_node_in_group("hud");
		if (hud != nullptr && ammo_item.is_valid()) {
			hud->call("toast", String("No %s left") % ammo_item->get("display_name"));
		}
		return;
	}
	const int taken = magazine_size - magazine < available ? magazine_size - magazine : available;
	Object *inventory = ObjectDB::get_instance(_inventory_id);
	if (inventory != nullptr) {
		inventory->call("remove_item", ammo_item, taken);
	}
	magazine += taken;
	_cooldown = reload_time;
	if (reload_sound != nullptr) {
		reload_sound->play();
	}
	_emit_ammo();
}

void PistolWeapon::_hitscan() {
	Node *shooter = get_tree()->get_first_node_in_group("player");
	const int pellets = stats.is_valid() ? (int)stats->get("pellets") : 1;
	for (int i = 0; i < pellets; i++) {
		const double spread = stats.is_valid() ? (double)stats->get("spread_degrees") : spread_degrees;
		const double reach = stats.is_valid() ? (double)stats->get("weapon_range") : fire_range;
		_fire_ray(spread, reach, shooter);
	}
	// a shot is loud: every enemy within earshot turns to it (a silenced weapon sets a small noise radius)
	const double loudness = stats.is_valid() ? (double)stats->get("noise_radius") : noise_radius;
	if (loudness > 0.0 && camera != nullptr) {
		const TypedArray<Node> enemies = get_tree()->get_nodes_in_group("enemies");
		for (int i = 0; i < enemies.size(); i++) {
			Node *enemy = Object::cast_to<Node>((Object *)enemies[i]);
			Node3D *body = Object::cast_to<Node3D>(enemy);
			if (enemy == nullptr || enemy == shooter || !enemy->has_method("hear_noise") || body == nullptr) {
				continue;
			}
			if ((double)body->get_global_position().distance_to(camera->get_global_position()) <= loudness) {
				enemy->call("hear_noise", camera->get_global_position(), loudness, shooter);
			}
		}
	}
}

// One ray from the camera: through `penetration` bodies, stopping at the first wall. Each damageable body it meets takes a DamageInfo.
void PistolWeapon::_fire_ray(double p_spread_deg, double p_reach, Node *p_shooter) {
	if (camera == nullptr) {
		return;
	}
	const Vector3 from = camera->get_global_position();
	const Basis basis = camera->get_global_transform().basis;
	Vector3 direction = -basis.get_column(2);
	if (p_spread_deg > 0.0) { // a random point of the cone the bullet may leave in
		const double spread = Math::deg_to_rad(p_spread_deg);
		direction = direction.rotated(basis.get_column(0), (real_t)UtilityFunctions::randf_range(-spread, spread));
		direction = direction.rotated(basis.get_column(1), (real_t)UtilityFunctions::randf_range(-spread, spread));
	}
	Vector3 origin = from;
	int passes_left = stats.is_valid() ? (int)stats->get("penetration") : 0;
	TypedArray<RID> excluded;
	while (true) {
		Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(origin, from + direction * (real_t)p_reach, HIT_MASK);
		query->set_exclude(excluded);
		const Dictionary hit = get_world_3d()->get_direct_space_state()->intersect_ray(query);
		if (hit.is_empty()) {
			return;
		}
		Node *collider = Object::cast_to<Node>((Object *)hit["collider"]);
		Node *target_health = collider != nullptr ? collider->get_node_or_null("Health") : nullptr;
		const Vector3 hit_position = hit["position"];
		const Vector3 hit_normal = hit["normal"];
		if (target_health == nullptr) {
			_spawn_bullet_hole(hit_position, hit_normal);
			return;
		}
		const double distance = (double)from.distance_to(hit_position);
		Variant info;
		if (stats.is_valid()) {
			info = stats->call("make_hit", distance, hit_position, hit_normal, direction, p_shooter);
		} else {
			Ref<DamageInfo> made = DamageInfo::make(damage, DamageInfo::BULLET, p_shooter);
			made->at(hit_position, hit_normal, direction);
			info = made;
		}

		if ((double)target_health->call("apply_hit", info) > 0.0) {
			DamageHitEffect::spawn(get_tree()->get_current_scene(), hit_position, hit_normal);
		}
		if (passes_left <= 0) {
			return;
		}
		passes_left -= 1;
		excluded.push_back(hit["rid"]);
		origin = hit_position + direction * 0.02f;
	}
}

void PistolWeapon::_spawn_bullet_hole(const Vector3 &p_pos, const Vector3 &p_normal) {
	MeshInstance3D *hole = memnew(MeshInstance3D);
	hole->set_mesh(_hole_mesh);
	get_tree()->get_current_scene()->add_child(hole);
	const Vector3 up = std::abs((double)p_normal.y) < 0.99 ? Vector3(0, 1, 0) : Vector3(0, 0, -1);
	// QuadMesh faces +Z, look_at points -Z at the target: aim into the surface so the visible face points back out along the normal.
	hole->look_at_from_position(p_pos + p_normal * 0.01f, p_pos - p_normal, up);
	// Tween is bound to the hole node, so it dies with it: no dangling timer callback if the scene reloads before the lifetime elapses.
	Ref<Tween> tween = hole->create_tween();
	tween->tween_interval(HOLE_LIFETIME);
	tween->tween_callback(Callable(hole, "queue_free"));
}

void PistolWeapon::_emit_ammo() {
	emit_signal("ammo_changed", magazine, reserve());
}

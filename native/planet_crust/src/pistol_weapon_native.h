#pragma once

// PistolWeapon in native code (it was actors/player/weapon_pistol.gd): the hitscan firearm viewmodel under the camera; owns the magazine. The reserve ammo lives in the player's
// Inventory (GDScript) as ammo_item stacks. The items, the weapon stats, the health and the damage info stay GDScript objects, read and called by name.

#include <godot_cpp/classes/audio_stream_player.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/omni_light3d.hpp>
#include <godot_cpp/classes/quad_mesh.hpp>
#include <godot_cpp/classes/resource.hpp>
#include <godot_cpp/variant/vector3.hpp>

namespace godot {

class PistolWeapon : public Node3D {
	GDCLASS(PistolWeapon, Node3D)

	Ref<Resource> weapon_item;
	Ref<Resource> ammo_item;
	double damage = 25.0;
	Ref<Resource> stats;
	double noise_radius = 35.0;
	double fire_range = 40.0;
	int magazine_size = 7;
	double fire_interval = 0.35;
	bool automatic = false;
	double spread_degrees = 0.0;
	double recoil_pitch = 0.014;
	double reload_time = 1.4;
	double aim_fov = 55.0;
	Vector3 hip_position = Vector3(0.24f, -0.21f, -0.46f);
	Vector3 aim_position = Vector3(0.0f, -0.165f, -0.38f);
	bool equipped = false;
	int magazine = 0;

	uint64_t _inventory_id = 0;
	double _cooldown = 0.0;
	double _flash_left = 0.0;
	double _base_fov = 75.0;
	Ref<QuadMesh> _hole_mesh;
	Camera3D *camera = nullptr;
	OmniLight3D *muzzle_flash = nullptr;
	AudioStreamPlayer *fire_sound = nullptr;
	AudioStreamPlayer *dry_sound = nullptr;
	AudioStreamPlayer *reload_sound = nullptr;

	double _chosen_fov(double p_fallback);
	void _try_fire();
	void _try_reload();
	void _hitscan();
	void _fire_ray(double p_spread_deg, double p_reach, Node *p_shooter);
	void _spawn_bullet_hole(const Vector3 &p_pos, const Vector3 &p_normal);

protected:
	static void _bind_methods();

public:
	void _ready() override;
	void _process(double p_delta) override;
	void setup(Object *p_inventory);
	void set_equipped(bool p_value);
	bool get_equipped() const { return equipped; }
	int reserve() const;
	void _emit_ammo();

	Ref<Resource> get_weapon_item() const { return weapon_item; }
	void set_weapon_item(const Ref<Resource> &p_value) { weapon_item = p_value; }
	Ref<Resource> get_ammo_item() const { return ammo_item; }
	void set_ammo_item(const Ref<Resource> &p_value) { ammo_item = p_value; }
	double get_damage() const { return damage; }
	void set_damage(double p_value) { damage = p_value; }
	Ref<Resource> get_stats() const { return stats; }
	void set_stats(const Ref<Resource> &p_value) { stats = p_value; }
	double get_noise_radius() const { return noise_radius; }
	void set_noise_radius(double p_value) { noise_radius = p_value; }
	double get_fire_range() const { return fire_range; }
	void set_fire_range(double p_value) { fire_range = p_value; }
	int get_magazine_size() const { return magazine_size; }
	void set_magazine_size(int p_value) { magazine_size = p_value; }
	double get_fire_interval() const { return fire_interval; }
	void set_fire_interval(double p_value) { fire_interval = p_value; }
	bool get_automatic() const { return automatic; }
	void set_automatic(bool p_value) { automatic = p_value; }
	double get_spread_degrees() const { return spread_degrees; }
	void set_spread_degrees(double p_value) { spread_degrees = p_value; }
	double get_recoil_pitch() const { return recoil_pitch; }
	void set_recoil_pitch(double p_value) { recoil_pitch = p_value; }
	double get_reload_time() const { return reload_time; }
	void set_reload_time(double p_value) { reload_time = p_value; }
	double get_aim_fov() const { return aim_fov; }
	void set_aim_fov(double p_value) { aim_fov = p_value; }
	Vector3 get_hip_position() const { return hip_position; }
	void set_hip_position(const Vector3 &p_value) { hip_position = p_value; }
	Vector3 get_aim_position() const { return aim_position; }
	void set_aim_position(const Vector3 &p_value) { aim_position = p_value; }
	int get_magazine() const { return magazine; }
	void set_magazine(int p_value) { magazine = p_value; }
};

} // namespace godot

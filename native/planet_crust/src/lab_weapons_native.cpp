#include "lab_weapons_native.h"

#include "pistol_weapon_native.h"

#include <godot_cpp/classes/capsule_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
Ref<Item> item(const String &p_name) {
	return lab_load<Item>("res://items/" + p_name + ".tres");
}

Inventory *inventory(const Player *p_player) {
	return p_player->get_node<Inventory>("Inventory");
}

Basis turned(const Vector3 &p_degrees) {
	return Basis::from_euler(p_degrees * Math::deg_to_rad(1.0));
}
} // namespace

// --- the check ---

StaticBody3D *WeaponsCheck::target(const Vector3 &p_at) {
	StaticBody3D *body = memnew(StaticBody3D);
	body->set_collision_layer(4); // the layer the weapons hit (damageable actors)
	Ref<CapsuleShape3D> capsule;
	capsule.instantiate();
	capsule->set_radius(0.4);
	capsule->set_height(1.8);
	CollisionShape3D *shape = memnew(CollisionShape3D);
	shape->set_shape(capsule);
	shape->set_position(Vector3(0.0, 0.9, 0.0));
	body->add_child(shape);
	Health *life = memnew(Health);
	life->set_name("Health");
	life->max_health = 100000.0;
	body->add_child(life);
	body->set_position(p_at);
	add_child(body);
	return body;
}

double WeaponsCheck::health(const StaticBody3D *p_target) {
	return p_target->get_node<Health>("Health")->current;
}

// Puts ONE target on the camera's forward ray (the shots and the melee follow the first-person camera, which the head bone drives: the target goes where it
// looks), its centre at the ray's height, and the other far away (they would shield each other).
void WeaponsCheck::aim(StaticBody3D *p_target, double p_distance) {
	const Transform3D view = player->camera->get_global_transform();
	far_target->set_global_position(Vector3(100.0, 0.0, 100.0));
	near_target->set_global_position(Vector3(100.0, 0.0, 100.0));
	p_target->set_global_position(view.origin - view.basis.get_column(2) * p_distance - Vector3(0.0, 0.9, 0.0));
}

LabTask WeaponsCheck::press(const char *p_action, int p_held, int p_after) {
	lab_press(p_action, true);
	co_await lab_physics_frames(this, p_held);
	lab_press(p_action, false);
	co_await lab_physics_frames(this, p_after);
}

LabTask WeaponsCheck::swing(Ref<Item> p_item, String p_name, double p_distance) {
	const PistolWeapon *pistol = Object::cast_to<PistolWeapon>(player->weapon), *gun = Object::cast_to<PistolWeapon>(player->machine_gun);
	check(player->toggle_equip_item(p_item), vformat("the %s did not equip", p_name));
	check(!pistol->get_equipped() && !gun->get_equipped(), vformat("a firearm is still out with the %s equipped", p_name));
	aim(near_target, p_distance);
	const double before = health(near_target), damage = p_item->get_melee_damage();
	co_await press("melee", 4, 121);
	const double hit = before - health(near_target);
	check(Math::is_equal_approx(hit, damage), vformat("the %s hit for %.1f, its damage is %.1f", p_name, hit, damage));
	co_await lab_physics_frames(this, 21);
}

LabTask WeaponsCheck::play() {
	const Ref<Item> pistol_item = item("pistol_9mm"), gun_item = item("machine_gun"), stick = item("stick"), staff = item("wayfarer_staff"), ammo = item("ammo_9mm");
	lab_floor(this, 60.0);
	lab_sun(this, Vector3(-50.0, 30.0, 0.0));
	far_target = target(Vector3(0.0, 0.0, -8.0));
	near_target = target(Vector3(0.0, 0.0, -1.55));
	player = lab_player(this);
	const PistolWeapon *pistol = Object::cast_to<PistolWeapon>(player->weapon), *gun = Object::cast_to<PistolWeapon>(player->machine_gun);
	co_await lab_physics_frames(this, 40);
	aim(far_target, 3.0);
	for (const Ref<Item> &one : { pistol_item, gun_item, stick, staff }) {
		inventory(player)->add_item(one, 1);
	}
	inventory(player)->add_item(ammo, 45);
	check(inventory(player)->count_of(ammo) == 45, vformat("45 rounds in the inventory, found %d", inventory(player)->count_of(ammo)));
	co_await lab_physics_frame(this);

	if (!player->is_item_equipped(pistol_item)) { // (it equips itself when it is the first weapon in the inventory)
		player->toggle_equip_item(pistol_item);
	}
	check(player->is_item_equipped(pistol_item), "the pistol did not equip");
	check(pistol->get_equipped() && !gun->get_equipped(), "the pistol rig is not the only firearm out");
	co_await press("reload", 4, 101); // the reload takes 1.4 s
	check(pistol->get_magazine() == pistol->get_magazine_size(), vformat("the pistol did not reload (magazine %d)", pistol->get_magazine()));
	aim(far_target, 3.0);
	int magazine = pistol->get_magazine();
	double before = health(far_target);
	co_await press("fire", 31, 0); // one press, held for a while: a semi-automatic pistol fires once
	check(magazine - pistol->get_magazine() == 1, vformat("the pistol fired %d shots for one press", magazine - pistol->get_magazine()));
	check(Math::is_equal_approx(before - health(far_target), pistol->get_damage()), vformat("the pistol hit for %.1f, its damage is %.1f", before - health(far_target), pistol->get_damage()));
	co_await lab_physics_frames(this, 31);

	check(player->toggle_equip_item(gun_item), "the machine gun did not equip");
	check(gun->get_equipped() && !pistol->get_equipped(), "the machine gun rig is not the only firearm out");
	co_await press("reload", 4, 171); // about 2 s
	check(gun->get_magazine() == gun->get_magazine_size(), vformat("the machine gun did not reload (magazine %d)", gun->get_magazine()));
	aim(far_target, 3.0);
	magazine = gun->get_magazine();
	before = health(far_target);
	co_await press("fire", 41, 0);
	const int shots = magazine - gun->get_magazine();
	check(shots >= 5 && shots <= 12, vformat("the machine gun fired %d shots in 40 frames (automatic: 5 to 12 expected)", shots));
	check(Math::is_equal_approx(before - health(far_target), shots * gun->get_damage()), vformat("the machine gun did %.1f damage for %d shots of %.1f", before - health(far_target), shots, gun->get_damage()));
	co_await lab_physics_frames(this, 21);

	co_await swing(stick, "stick", 1.2);
	co_await swing(staff, "staff", 1.9); // (its longer reach: past the stick's 1.6 m)
	finish();
}

// --- the grip ---

namespace {
// Where each weapon's grip is in the model's own space (up +y, muzzle towards -z) and the orientation it is held with.
struct Grip {
	const char *weapon;
	Vector3 point, degrees;
};
const Grip GRIPS[] = {
	{ "pistol_9mm", Vector3(0.0, -0.024, 0.044), Vector3(0.0, 180.0, 180.0) },
	{ "machine_gun", Vector3(0.0, -0.12, 0.106), Vector3(0.0, 180.0, 180.0) },
	{ "stick", Vector3(0.0, 0.0, 0.28), Vector3(90.0, 0.0, 0.0) },
	{ "wayfarer_staff", Vector3(0.0, 0.0, 0.0), Vector3(90.0, 0.0, 0.0) },
};
} // namespace

void WeaponsGripLab::_ready() {
	weapon = lab_env("WEAPON", "pistol_9mm");
	lab_floor(this, 20.0);
	lab_sun(this, Vector3(-40.0, 30.0, 0.0));
	lab_sky(this, Color(0.2, 0.22, 0.26), Color(0.7, 0.7, 0.75));
	player = lab_player(this);
	camera = memnew(Camera3D);
	camera->set_fov(30.0);
	add_child(camera);
	task = play();
}

std::vector<WeaponsGripLab::Pose> WeaponsGripLab::poses() const {
	std::vector<Pose> out;
	const PackedFloat64Array rotation = lab_env("GRIP_ROT").split_floats(",");
	if (rotation.size() == 3) {
		for (const double x : { -0.06, 0.0, 0.06 }) {
			for (const double y : { 0.0, 0.06, 0.12 }) {
				for (const double z : { -0.04, 0.04 }) {
					out.push_back({ Vector3(rotation[0], rotation[1], rotation[2]), Vector3(x, y, z) });
				}
			}
		}
		return out;
	}
	if (!lab_env("GRIP_USE_ITEM").is_empty()) {
		return std::vector<Pose>(5);
	}
	PackedVector3Array seen;
	for (int i = 0; i < 64; i++) {
		const Vector3 degrees = Vector3(i / 16, i / 4 % 4, i % 4) * 90.0, shown = turned(degrees).xform(Vector3(1.0, 2.0, 3.0)).round();
		if (!seen.has(shown)) {
			seen.push_back(shown);
			out.push_back({ degrees, Vector3() });
		}
	}
	return out;
}

LabTask WeaponsGripLab::play() {
	constexpr int CROP = 420, COLUMNS = 6;
	const Vector3 views[] = { Vector3(1.0, 0.1, 0.0), Vector3(0.0, 0.1, -1.0), Vector3(0.0, 0.1, 1.0), Vector3(-1.0, 0.1, 0.0), Vector3(0.7, 0.9, 0.0) };
	const bool own_pose = !lab_env("GRIP_USE_ITEM").is_empty();
	const double distance = lab_env("GRIP_DIST", "2").to_float();
	const std::vector<Pose> tried = poses();
	co_await lab_physics_frames(this, 40);
	const Ref<Item> held = item(weapon);
	inventory(player)->add_item(held, 1);
	inventory(player)->add_item(item("ammo_9mm"), 45);
	if (!player->is_item_equipped(held)) {
		player->toggle_equip_item(held);
	}
	co_await lab_physics_frames(this, 20);
	Node3D *model = player->body->_equipped_model;
	if (model == nullptr) {
		UtilityFunctions::print("GRIP_ERROR no held model for ", weapon);
		get_tree()->quit(1);
		co_return;
	}
	if (!lab_env("GRIP_FIT").is_empty()) {
		fit(model);
	}
	const Node3D *hand = Object::cast_to<Node3D>(model->get_parent()); // the bone attachment
	Ref<Image> sheet;
	for (int i = 0; i < (int)tried.size(); i++) {
		if (!own_pose) {
			model->set_position(tried[i].position);
			model->set_rotation_degrees(tried[i].degrees);
		}
		for (int frame = 0; frame < 4; frame++) {
			const Vector3 at = hand->get_global_position();
			camera->look_at_from_position(at + (own_pose ? views[i] : Vector3(1.0, 0.05, 0.0)).normalized() * distance, at);
			camera->make_current();
			co_await lab_physics_frame(this);
		}
		const Ref<Image> image = get_viewport()->get_texture()->get_image();
		if (sheet.is_null()) {
			sheet = Image::create(COLUMNS * CROP, ((int)tried.size() + COLUMNS - 1) / COLUMNS * CROP, false, image->get_format());
		}
		const Vector2i corner = Vector2i(camera->unproject_position(hand->get_global_position())) - Vector2i(CROP / 2, CROP / 2);
		sheet->blit_rect(image, Rect2i(corner, Vector2i(CROP, CROP)).intersection(Rect2i(Vector2i(), image->get_size())), Vector2i(i % COLUMNS, i / COLUMNS) * CROP);
		UtilityFunctions::print("GRIP_TILE ", i, " rotation ", tried[i].degrees, " position ", tried[i].position);
	}
	const String out = lab_env("GRIP_OUT", vformat("E:/Temp/claude/ikvideo/grip_%s.png", weapon));
	sheet->save_png(out);
	UtilityFunctions::print("GRIP_SHEET ", out);
	get_tree()->quit();
}

void WeaponsGripLab::fit(Node3D *p_model) const {
	const Skeleton3D *skeleton = player->skeleton;
	Vector3 knuckles;
	int count = 0;
	for (const char *role : { "RightHandIndex1", "RightHandMiddle1", "RightHandRing1", "RightHandPinky1" }) {
		const int bone = skeleton->find_bone(player->body->resolve_bone_name(role));
		if (bone >= 0) {
			knuckles += skeleton->get_global_transform().xform(skeleton->get_bone_global_pose(bone).origin);
			count++;
		}
	}
	const Grip *grip = nullptr;
	for (const Grip &one : GRIPS) {
		grip = weapon == one.weapon ? &one : grip;
	}
	if (count == 0 || grip == nullptr) {
		UtilityFunctions::print(count == 0 ? "GRIP_ERROR no knuckle bones" : "GRIP_ERROR no grip point for this weapon");
		return;
	}
	Vector3 local = Object::cast_to<Node3D>(p_model->get_parent())->get_global_transform().affine_inverse().xform(knuckles / count);
	local += local.normalized() * 0.03; // (a little towards the fingers: the handle goes through the curled fingers)
	const Vector3 position = local - turned(grip->degrees).xform(grip->point);
	p_model->set_rotation_degrees(grip->degrees);
	p_model->set_position(position);
	UtilityFunctions::print("GRIP_FIT ", weapon, " held_rotation_degrees = Vector3", grip->degrees, "  held_position = Vector3", position.snapped(Vector3(0.005, 0.005, 0.005)), " (", count, " knuckle bones)");
}

// --- the pictures ---

void WeaponsLook::_ready() {
	folder = lab_env("WEAPONS_SHOTS", "E:/Temp/claude/ikvideo");
	lab_floor(this, 60.0);
	lab_box_mesh(this, Vector3(60.0, 1.0, 60.0), Vector3(0.0, -0.5, 0.0), lab_paint(Color(0.3, 0.32, 0.3)));
	lab_sun(this, Vector3(-55.0, 35.0, 0.0), 0.9);
	lab_sky(this, Color(0.12, 0.14, 0.18), Color(0.6, 0.62, 0.68), 0.6);
	double x = -0.9;
	for (const char *name : { "stick", "pistol_9mm", "machine_gun", "ammo_9mm" }) { // the pickups, in a row
		ItemPickup *pickup = lab_scene<ItemPickup>("res://levels/props/item_pickup.tscn");
		pickup->item = item(name);
		pickup->set_position(Vector3(x, 0.03, -3.2));
		add_child(pickup);
		x += 0.6;
	}
	player = lab_player(this);
	task = play();
}

void WeaponsLook::equip(const Ref<Item> &p_item) {
	if (!player->is_item_equipped(p_item)) {
		player->toggle_equip_item(p_item);
	}
}

// Waits (the weapon settles in the hand), then the picture.
LabTask WeaponsLook::shot(String p_name, int p_wait) {
	co_await lab_physics_frames(this, p_wait);
	lab_picture(this, vformat("%s/weapons_%s.png", folder, p_name));
	UtilityFunctions::print("WEAPONS_SHOT ", p_name);
}

LabTask WeaponsLook::play() {
	const Ref<Item> stick = item("stick"), pistol = item("pistol_9mm"), gun = item("machine_gun");
	Camera3D *close = memnew(Camera3D);
	close->set_fov(45.0);
	add_child(close);
	close->look_at_from_position(Vector3(0.0, 0.55, -2.55), Vector3(0.0, 0.0, -3.2));
	co_await lab_physics_frames(this, 40);
	for (const Ref<Item> &one : { pistol, gun, stick }) {
		inventory(player)->add_item(one, 1);
	}
	inventory(player)->add_item(item("ammo_9mm"), 45);
	close->set_current(true);
	co_await shot("pickups", 21);

	player->camera->set_current(false);
	player->debug_cam->make_current();
	player->third_person_arm->set_length(1.7);
	player->_look_yaw = -1.3; // the head (and the third-person camera on its arm) turn to the right: the right hand is seen
	equip(stick);
	co_await shot("hand_stick");
	equip(pistol);
	co_await shot("hand_pistol");
	equip(gun);
	co_await shot("hand_machine_gun");
	player->_look_yaw = 0.0;
	lab_press("debug_camera", true); // first person
	lab_press("debug_camera", false);
	equip(pistol);
	co_await shot("fp_pistol_hip");
	Input::get_singleton()->action_press("aim");
	co_await shot("fp_pistol_aim");
	equip(gun);
	co_await shot("fp_machine_gun_aim");
	Input::get_singleton()->action_release("aim");
	co_await shot("fp_machine_gun_hip");
	get_tree()->quit();
}

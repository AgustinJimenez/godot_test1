#pragma once

// The weapon labs of tests/manual/weapons.

#include "game_items_native.h"
#include "lab_check_native.h"
#include "lab_stage_native.h"

#include <vector>

namespace godot {

// The stick, the staff, the pistol and the machine gun through the real Player: equipping (one at a time), reloading from the shared 9mm ammo, a
// semi-automatic pistol (one shot per press), an automatic machine gun (many while the trigger is held), the damage of each and the melee damage and reach.
//   godot --headless --fixed-fps 60 --quit-after 1800 --path . res://tests/manual/weapons/weapons_check.tscn   -> WEAPONS_RESULT PASS / FAIL
class WeaponsCheck : public LabCheck {
	GDCLASS(WeaponsCheck, LabCheck)

	Player *player = nullptr;
	StaticBody3D *far_target = nullptr, *near_target = nullptr;

	StaticBody3D *target(const Vector3 &p_at);
	static double health(const StaticBody3D *p_target);
	void aim(StaticBody3D *p_target, double p_distance);
	LabTask press(const char *p_action, int p_held, int p_after);
	LabTask swing(Ref<Item> p_item, String p_name, double p_distance);

protected:
	static void _bind_methods() {}
	LabTask play() override;

public:
	WeaponsCheck() { verdict = "WEAPONS_RESULT"; }
};

// How a weapon sits in the hand (windowed). $WEAPON (stick | wayfarer_staff | pistol_9mm | machine_gun) is held in the right hand in each of the 24
// axis-aligned orientations with the model's origin at the hand bone; one contact sheet is saved to $GRIP_OUT. Pick the natural orientation by eye, then tune
// the position in the item's `held_position`.
//   $GRIP_USE_ITEM=1 the item's own held pose from the right, the front, behind, the left and above   $GRIP_DIST=M the camera's distance
//   $GRIP_ROT=x,y,z this rotation at 18 offsets instead   $GRIP_FIT=1 prints (and applies) the held_position that puts the grip at the knuckles
class WeaponsGripLab : public Node3D {
	GDCLASS(WeaponsGripLab, Node3D)

	struct Pose {
		Vector3 degrees, position;
	};
	Player *player = nullptr;
	Camera3D *camera = nullptr;
	String weapon;
	LabTask task;

	std::vector<Pose> poses() const;
	void fit(Node3D *p_model) const;
	LabTask play();

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
};

// Pictures (windowed) saved to $WEAPONS_SHOTS: the pickups on the floor, each weapon in the character's hand (third person, from the right) and the
// first-person view at the hip and aiming.
class WeaponsLook : public Node3D {
	GDCLASS(WeaponsLook, Node3D)

	Player *player = nullptr;
	String folder;
	LabTask task;

	void equip(const Ref<Item> &p_item);
	LabTask shot(String p_name, int p_wait = 41);
	LabTask play();

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
};

} // namespace godot

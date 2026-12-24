#pragma once

// The items lab (tests/manual/items/item_lab.tscn): a table with an apple, a medikit, a stone and a metal bar. A scripted player takes each one (the right hand
// reaches it, the item goes in the hand and the inventory), eats the apple, uses the medikit, strikes with the stone and throws it, walks and strikes with the bar and puts
// it away, picks a stone from the floor and throws it at the dummy and at an NPC. It prints one ITEM_CHECK line.
//   godot --headless --fixed-fps 60 --path . res://tests/manual/items/item_lab.tscn -- --item-check   (without it the lab stays open at the end)
//   --third the third-person camera   --side | --side-floor | --upper | --hand-cam a fixed camera beside the table (or one that follows the hand)
//   --item-shots --shot-dir=DIR the view every few frames while the hand moves   --apple-only take the apple, hold it for 5 s, finish
//   --bar-item=ID the bar's steps with this item instead   --joint-log[=trace] every joint of the final pose watched for a snap (LabJointRecorder)

#include "game_items_native.h"
#include "hand_hold_ik_native.h"
#include "lab_check_native.h"
#include "lab_joint_recorder_native.h"
#include "lab_stage_native.h"
#include "player_item_hands_native.h"

#include <godot_cpp/classes/rigid_body3d.hpp>

#include <map>

namespace godot {

class ItemLab : public Node3D {
	GDCLASS(ItemLab, Node3D)

	struct ArmPlace { // the right hand and elbow against the player
		bool known = false;
		Vector3 hand, elbow;
	};

	Player *player = nullptr;
	PlayerItemHands *hands = nullptr;
	LabJointRecorder *joints = nullptr;
	Camera3D *side_camera = nullptr;
	Node3D *dummy = nullptr;
	std::map<String, ItemPickup *> pickups;
	LabTask task;
	PackedStringArray failures, done;
	String doing = "start", shot_dir;
	int frame = 0, shot_index = 0;
	bool shots = false, hand_camera = false, focused = false, struck = false;
	Vector3 hand_focus;
	double throw_speed = 0.0;

	// measures over the run
	int eye_inside_frames = 0, table_frames = 0, torso_frames = 0;
	double eye_clearance = 99.0, torso_worst = 0.0, eat_nearest_head = INFINITY;
	Dictionary table_parts, torso_parts, updates; // updates: process frame -> how many times the skeleton was
	ArmPlace last_arm, last_final;
	Array arm_jumps, final_jumps; // [mm, what it was doing, mode, frame]

	void build();
	PlayerHandHoldIKModifier *modifier() const { return Object::cast_to<PlayerHandHoldIKModifier>(hands->get_modifier()); }
	void expect(bool p_ok, const String &p_what);
	bool holds(const String &p_id) const;
	int owned(const String &p_id) const;
	void place(const Vector3 &p_at, double p_pitch_degrees);
	LabTask take(String p_id);
	LabTask free_hands(int p_wait = 0); // waits, and then until the hands are not busy
	LabTask throw_at(Node3D *p_target, String p_what);
	LabTask play();
	void finish();

	void note_jump(ArmPlace &r_last, const ArmPlace &p_now, double p_limit, Array &r_jumps) const;
	void measure_arm();
	void measure_clipping();
	void measure_eye();
	void on_pose();
	void on_struck(const Variant &) { struck = true; }
	void on_thrown(Object *p_body);

protected:
	static void _bind_methods() {}

public:
	void _ready() override;
	void _physics_process(double p_delta) override;
	void _process(double p_delta) override;
};

} // namespace godot

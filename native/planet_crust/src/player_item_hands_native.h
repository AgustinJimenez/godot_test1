#pragma once

// PlayerItemHands in native code (it was actors/player/items/player_item_hands.gd): the right hand and the items. Reaching for a pickup, carrying it, throwing it, eating / using it.
// The hand is placed by two-bone arm IK (PlayerHandHoldIKModifier, its own instance) over whatever the body animation does. The items, the inventory, the HUD and the health stay
// GDScript objects: they are read and called by name.

#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/variant.hpp>
#include <godot_cpp/variant/vector3.hpp>

namespace godot {

class Player;
class PlayerBody;
class Skeleton3D;

class PlayerItemHands : public Node {
	GDCLASS(PlayerItemHands, Node)

public:
	enum Mode { IDLE, REACH, RETURN, WINDUP, SWING, FOLLOW, EAT, STRIKE, STOW, CLIP_THROW, CLIP_SWING, CLIP_EAT };

private:
	struct Grasp {
		bool valid = false;
		Vector3 wrist;
		Vector3 aim;
		Vector3 palm;
		double turn = 0.0;
	};
	struct Orient {
		bool valid = false;
		Vector3 aim;
		Vector3 palm;
		double weight = 0.0;
		double turn = 0.0;
	};

	uint64_t player_id = 0;
	int mode = IDLE;
	Variant carried;
	uint64_t modifier_id = 0;
	double wrist_error = 0.0;
	Array reach_errors;

	double _t = 0.0;
	uint64_t _pickup_id = 0;
	Vector3 _from;
	double _roll_blend = 0.0;
	double _torso_turn = 0.0;
	double _elbow_blend = 0.0;
	double _elbow_base = 0.9;
	double _frame_delta = 0.016;
	int _age = 0;
	double _return_scale = 1.0;
	double _weight_at_begin = 0.0;
	bool _grabbed = false;
	bool _released = false;
	int _arm_idx = -1;
	bool _crouched_by_hands = false;
	bool _low_pickup = false;
	bool _approaching = false;
	bool _stand_wanted = false;
	Vector3 _stand_point;
	double _stand_yaw = 0.0;
	double _approach_time = 0.0;
	StringName _clip_name;
	Dictionary _feet;
	double _carry_weight = 0.0;
	Grasp _grasp;
	Vector3 _from_wrist;
	double _grasp_end = 0.0;
	double _reach_open = 0.0;
	bool _return_from_reach = false;
	bool scrub_active = false;
	double scrub_time = 0.0;

	Player *_player() const;
	PlayerBody *_body() const;
	Skeleton3D *_skeleton() const;
	Object *_modifier() const;
	Node3D *_pickup() const;
	Object *_carried() const;
	Variant _cget(const char *p_name) const; // a property of what is carried
	Variant _mget(const char *p_name) const;
	void _mset(const char *p_name, const Variant &p_value) const;
	bool _has_finger_grip(Object *p_item) const;
	Node *_player_child(const char *p_name) const;

	void _warm_up_hand();
	bool _play_clip(const StringName &p_clip, double p_speed, double p_contact, int p_mode);
	void _update_grip();
	Vector3 _pickup_palm_facing();
	Vector3 _palm_facing();
	void _begin(int p_mode);
	void _capture_feet();
	void _start_pickup_clip();
	void _plan_stand();
	double _flat_distance_to_pickup();
	void _approach(double p_delta);
	void _reach(double p_delta);
	double _lift_time() const;
	void _return();
	void _throw();
	void _stow();
	void _strike();
	void _land_blow();
	void _eat();
	void _take_pickup();
	void _release_thrown(const Vector3 &p_from);
	Node *_make_projectile(Object *p_item);
	void _consume_carried();
	void _aim_hand(const Vector3 &p_hand_point, double p_weight, const Vector3 *p_wrist_override = nullptr, const Orient *p_orient = nullptr);
	void _squat();
	void _lean_towards(const Vector3 &p_hand_point, double p_weight);
	Vector3 _wrist_target(const Vector3 &p_hand_point);
	Vector3 _wrist_world();
	Vector3 _palm_point_world();
	Vector3 _animation_elbow_direction();
	Vector3 _animation_palm_point();
	Grasp _grasp_pose();
	double _carry_goal_weight();
	bool _first_person() const;
	void _scrub_step();

protected:
	static void _bind_methods();

public:
	Vector3 _shoulder();
	Vector3 _eye() const;
	Vector3 _stand_eye();
	Basis _aim_basis() const;
	Vector3 _carry_point();
	Vector3 _pickup_point();
	double _slow() const;
	bool _ready_skeleton();
	void _end();

	void _ready() override;
	void _physics_process(double p_delta) override;

	Object *setup(Object *p_player);
	static void _ensure_actions();
	double pick_reach_duration() const;
	double pick_total_duration() const;
	double pick_time() const;
	bool is_busy() const { return mode != IDLE; }
	bool pick_up(Object *p_pickup);
	bool throw_carried();
	bool can_swing();
	bool swing_carried();
	bool stow_carried();
	bool use_carried();
	Node3D *pickup_model(Object *p_pickup) const;
	void _on_clip_contact(const StringName &p_animation);
	void _on_clip_finished(const StringName &p_animation);
	void _on_thrown_hit(Node *p_hit, Node *p_body, Object *p_item);
	void _on_warm_up_timeout();

	// bound properties
	Object *get_player() const;
	int get_mode() const { return mode; }
	void set_mode(int p_value) { mode = p_value; }
	Variant get_carried() const { return carried; }
	void set_carried(const Variant &p_value) { carried = p_value; }
	Object *get_modifier() const { return _modifier(); }
	double get_wrist_error() const { return wrist_error; }
	Array get_reach_errors() const { return reach_errors; }
	double get_t() const { return _t; }
	void set_t(double p_value) { _t = p_value; }
	bool get_approaching() const { return _approaching; }
	void set_approaching(bool p_value) { _approaching = p_value; }
	bool get_scrub_active() const { return scrub_active; }
	void set_scrub_active(bool p_value) { scrub_active = p_value; }
	double get_scrub_time() const { return scrub_time; }
	void set_scrub_time(double p_value) { scrub_time = p_value; }
	Object *get_pickup() const;
	void set_pickup(Object *p_value);
	bool get_stand_wanted() const { return _stand_wanted; }
	Vector3 get_stand_point() const { return _stand_point; }
	double get_stand_yaw() const { return _stand_yaw; }

	static String mode_name(int p_mode);
	static double reach_time();
	static double wrist_back();
};

} // namespace godot

VARIANT_ENUM_CAST(godot::PlayerItemHands::Mode);

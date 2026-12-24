#pragma once

// The DG_GAME_SAMPLE locomotion port (tests/manual/dg_game_sample_locomotion, whose README has the recovered numbers and their sources): a third-person walk built on the recovered
// UBendCharacterMovementComponent, in its own scene so that it does not touch the game's player.
//   DGLocomotionMachine   idle, move, turn in place, air. Its predicates have the names of the recovered UFunctions, so that the port can be checked against them.
//   DGLocomotionBody      the capsule: it takes a direction in the world and moves, turns, climbs steps and crouches
//   DGLocomotionVisual    what the body looks like: the game's own rig and clips (DGPlayerVisual) or the Y Bot with the project's ALS clips (DGYBotVisual)
// The lab, its viewer and the checks are in lab_dg_stage_native.h.

#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/animation_node_animation.hpp>
#include <godot_cpp/classes/animation_node_state_machine.hpp>
#include <godot_cpp/classes/animation_node_state_machine_playback.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/animation_tree.hpp>
#include <godot_cpp/classes/capsule_shape3d.hpp>
#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>

#include <vector>

namespace godot {

class DGLocomotionMachine {
public:
	enum State { IDLE, MOVE, TURN, AIR };

	// What the body says before every tick.
	double input_magnitude = 0.0; // 0..1
	double angle_to_input = 0.0; // degrees from where the capsule looks to where it is asked to go; positive is left
	double planar_speed = 0.0;
	bool on_floor = true;

	State state = IDLE;
	double turn_elapsed = 0.0, turn_duration = 0.0;
	double turn_angle = 0.0; // degrees: what the turn corrects

	void tick(double p_delta);
	double yaw_step(); // radians to turn this frame, in TURN
	String name() const;

private:
	double turn_yaw = 0.0, turned = 0.0; // radians

	bool wants_to_transition_idle_to_move() const;
	bool wants_to_transition_idle_to_turn() const;
	bool wants_to_transition_move_to_idle() const;
	bool wants_to_transition_move_to_turn() const;
	bool can_early_out_any_turn_in_progress() const;
	void begin_turn();
};

class DGLocomotionBody : public CharacterBody3D {
	GDCLASS(DGLocomotionBody, CharacterBody3D)

	Ref<CapsuleShape3D> capsule;
	CollisionShape3D *collision = nullptr;
	Node3D *stand_in = nullptr; // a capsule with a nose, for when there is no character
	double height = 0.0;
	bool jump_wanted = false;
	bool stuck_to_floor = false; // the sweep glued it down this frame
	double stick_time_left = 0.0;
	double speed_ratio = 0.0;
	Vector3 move_direction;
	double move_magnitude = 0.0;

	void tick_posture(double p_delta);
	void tick_facing(double p_delta);
	void tick_velocity(double p_delta);
	void tick_air(double p_delta);
	void try_step_up();
	void stick_to_floor(double p_delta);
	double target_speed() const;
	double angle_to_input() const; // radians
	Vector3 forward() const;

protected:
	static void _bind_methods() {}

public:
	DGLocomotionMachine machine;
	bool wants_sprint = false, wants_crouch = false;
	double facing_yaw = 0.0; // radians; it looks along -Z

	void set_move_input(const Vector3 &p_direction, double p_magnitude); // in the world
	void request_jump() { jump_wanted = true; }
	void hide_stand_in() { stand_in->hide(); }
	double get_speed_ratio() const { return speed_ratio; } // 0..1 of the sprint: GetMoveSpeedForAnimationSelectionAndScaling
	double get_planar_speed() const;
	double get_capsule_height() const { return capsule->get_height(); }
	double get_slope() const; // degrees along the way it moves: up is positive
	bool is_grounded() const { return is_on_floor() || stuck_to_floor; } // (is_on_floor() misses the frames where the sweep holds it down)

	void _ready() override;
	void _physics_process(double p_delta) override;
};

class DGLocomotionVisual : public Node3D {
	GDCLASS(DGLocomotionVisual, Node3D)

protected:
	struct Point {
		const char *clip;
		double x, y; // m/s to the right and forward
	};

	Node3D *model = nullptr;
	Ref<AnimationNodeStateMachine> states;
	Ref<AnimationNodeStateMachinePlayback> playback;
	StringName turn_state;

	static void _bind_methods() {}

	bool load_model(const String &p_path);
	Ref<AnimationNodeAnimation> clip_node(const String &p_clip) const;
	Ref<AnimationRootNode> plane(const std::vector<Point> &p_points, double p_reach, const String &p_prefix = String()) const; // a 2D blend space of the clips there are
	void start_tree(); // every state can go to every other
	bool has_state(const StringName &p_state) const { return states->has_node(p_state); }
	void travel(const StringName &p_state);
	Vector2 local_velocity() const; // to the right, forward
	virtual void build() {}

public:
	DGLocomotionBody *body = nullptr; // set before it enters the tree
	AnimationPlayer *player = nullptr;
	AnimationTree *tree = nullptr;
	Skeleton3D *skeleton = nullptr;

	String playing() const { return playback.is_valid() ? String(playback->get_current_node()) : String(); }
	Vector2 blend_position() const { return tree->get("parameters/Locomotion/blend_position"); }
	bool knows(const StringName &p_state) const { return has_state(p_state); }
	PackedStringArray state_names() const;
	virtual void sync(double p_delta) {} // once a physics frame

	void _ready() override { build(); }
};

// The project's retargeted ALS clips on the Y Bot. Its turn clips turn in place (their hips end as they began), so they go on top of the capsule's own turn.
class DGYBotVisual : public DGLocomotionVisual {
	GDCLASS(DGYBotVisual, DGLocomotionVisual)

	void sync_turn();

protected:
	static void _bind_methods() {}
	void build() override;

public:
	void sync(double p_delta) override;
};

// The character baked from the game itself: player_locomotion.glb, its 547-bone skeleton and 37 clips (see the README). The body only says "air", so jump, fall, step down and landing are told apart here,
// by the vertical speed and the height of the drop. A turn clip carries the whole turn in the skeleton, so the model is turned back by what the capsule turned, or the character would turn twice.
class DGPlayerVisual : public DGLocomotionVisual {
	GDCLASS(DGPlayerVisual, DGLocomotionVisual)

	enum Air { GROUNDED, JUMP, FALL, STEP, EDGE, LAND };

	Air air = GROUNDED;
	bool turning = false;
	double turn_base_yaw = 0.0;
	double land_time_left = 0.0;
	double fall_speed = 0.0; // the fastest of this fall (negative)
	bool grounded_once = false; // before that, falling onto the floor is not a landing
	int slope_side = 0; // 1 up, -1 down
	double air_time = 0.0;

	bool sync_air(double p_delta);
	void sync_airborne();
	void start_land();
	void sync_turn();
	bool sync_slope();
	double drop_below(double p_limit) const;
	double ring_speed() const;

protected:
	static void _bind_methods() {}
	void build() override;

public:
	void sync(double p_delta) override;
};

} // namespace godot

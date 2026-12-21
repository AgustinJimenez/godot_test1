#pragma once

// The small classes the climb is wired together with, once GDScript faces: the hang's feet and hand shuffle (the native cores with the names the scripts know them by),
// the wall of holds, the zipline and monkey bars nodes, the F8 toggle and the install that puts climbing on a Player.

#include "climb_feet_native.h"
#include "climb_shuffle_native.h"
#include "climb_wall_native.h"

#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/ref_counted.hpp>

namespace godot {

class PlayerClimb;

// The feet of a hang. `native` is the object itself (the scripts reached the core through it).
class ClimbFootSteps : public ClimbFeetNative {
	GDCLASS(ClimbFootSteps, ClimbFeetNative)

protected:
	static void _bind_methods();

public:
	ClimbFootSteps();
	Object *get_native() { return this; }
};

// Hand over hand along a ledge.
class ClimbHandShuffle : public ClimbShuffleNative {
	GDCLASS(ClimbHandShuffle, ClimbShuffleNative)

protected:
	static void _bind_methods();

public:
	ClimbHandShuffle();
	Object *get_native() { return this; }
	void set_seed(int64_t p_seed);
	static double home_const() { return 0.22; }
};

// Free climbing on a wall of holds: gives the input and the player's place to the native search and writes the result to the player and the IK.
class ClimbWall : public RefCounted {
	GDCLASS(ClimbWall, RefCounted)

	Ref<ClimbWallNative> native;
	ObjectID climb_id;
	ObjectID player_id;

protected:
	static void _bind_methods();

public:
	ClimbWall();
	Object *get_native() { return native.ptr(); }
	Vector3 get_normal() const;
	Ref<ClimbWall> setup(Object *p_climb, Object *p_player);
	bool begin();
	bool update(double p_delta, const Vector2 &p_input);
	bool at_top(const Vector2 &p_input);
	bool pick_blocked(const Vector2 &p_input);
};

// A taut line from this node to `end`, drawn as a thin cylinder; the climb finds it in its group.
class ClimbZipline : public Node3D {
	GDCLASS(ClimbZipline, Node3D)

	Vector3 end = Vector3(12.0, -2.0, 0.0);
	double thickness = 0.02;
	StringName group = "zipline";

protected:
	static void _bind_methods();

public:
	void _ready() override;
	Vector3 get_end() const { return end; }
	void set_end(const Vector3 &p_end) { end = p_end; }
	double get_thickness() const { return thickness; }
	void set_thickness(double p_thickness) { thickness = p_thickness; }
	StringName get_group() const { return group; }
	void set_group(const StringName &p_group) { group = p_group; }
	Vector3 start_point() const;
	Vector3 end_point() const;
};

class ClimbMonkeyBars : public ClimbZipline {
	GDCLASS(ClimbMonkeyBars, ClimbZipline)

protected:
	static void _bind_methods() {}

public:
	ClimbMonkeyBars();
};

// Debug switch for climbing (F8) on the Player this node sits under.
class ClimbToggle : public Node {
	GDCLASS(ClimbToggle, Node)

protected:
	static void _bind_methods() {}

public:
	void _unhandled_key_input(const Ref<InputEvent> &p_event) override;
};

// Puts climbing on a Player (opt-in: the F8 toggle and the labs call it).
class PlayerClimbInstall : public RefCounted {
	GDCLASS(PlayerClimbInstall, RefCounted)

protected:
	static void _bind_methods();

public:
	static Ref<RefCounted> install(Object *p_player);
	static void remove(Object *p_player);
};

} // namespace godot

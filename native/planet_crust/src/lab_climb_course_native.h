#pragma once

// The climb course (task 109): every traversal the climb has, in a row from west to east with a sign at each, on its own floor with a pool: place the node
// anywhere (its stations are in its own coordinates; the pool's water uses the node's place). Built by the general playground.

#include "planet_support_native.h"

#include <vector>

namespace godot {

// A pool for the playground: the player's swimming (WorldSwim: wading slows the walk, over a metre deep it floats and swims, jump rises, crouch dives) with
// the water standing at `surface` inside the rectangle `area` (x, z) and nowhere else. No sea, no rivers: a basin for trying the swim and the dive.
class ClimbPlaygroundPool : public WorldSwim {
	GDCLASS(ClimbPlaygroundPool, WorldSwim)

protected:
	static void _bind_methods() {}
	double _water_level(CharacterBody3D *p_player) override;
	Vector2 _flow(CharacterBody3D *) override { return Vector2(); }

public:
	double surface = 0.0;
	Rect2 area;
};

class ClimbCourse : public Node3D {
	GDCLASS(ClimbCourse, Node3D)

	void floor_and_pool();
	void build_stations();
	void box(const Vector3 &p_at, const Vector3 &p_size, const Color &p_color = Color(-1.0, 0.0, 0.0)); // (no colour: the plain material)
	void pole(const Vector3 &p_at, double p_radius, double p_height);
	void sign(const Vector3 &p_at, const String &p_text);

protected:
	static void _bind_methods() {}

public:
	struct Station {
		const char *label;
		Vector3 from; // where to visit it from: the player stands 6 m south of the station's line, looking north
	};
	static const std::vector<Station> &stations();

	ClimbPlaygroundPool *pool = nullptr; // its `target` is who swims in it
	void _ready() override;
};

} // namespace godot

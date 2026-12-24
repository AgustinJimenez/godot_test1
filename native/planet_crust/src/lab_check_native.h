#pragma once

// What the checks of tests/manual share: a node that is one task, counts its failures and ends the run with a verdict line.
//   LabTask MyCheck::play() { co_await lab_physics_frames(this, 5); check(ok, "what"); finish(); }

#include "lab_script.h"

#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/input_event_action.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/static_body3d.hpp>

namespace godot {

class LabCheck : public Node3D {
	GDCLASS(LabCheck, Node3D)

	LabTask task;
	void begin() { task = play(); }

protected:
	String verdict = "LAB_CHECK"; // the word the verdict line starts with
	PackedStringArray failures;

	static void _bind_methods() {}

	virtual LabTask play() { co_return; }
	void check(bool p_ok, const String &p_what); // a failure is printed at once
	void finish(); // `<verdict> PASS`, or FAIL and how many; quits with 0 or 1

	StaticBody3D *add_box_body(const Vector3 &p_size, const Vector3 &p_centre, uint32_t p_layer = 1); // (at the origin, its shape round p_centre)
	StaticBody3D *add_floor(double p_side = 300.0) { return add_box_body(Vector3(p_side, 1.0, p_side), Vector3(0.0, -0.5, 0.0)); }

public:
	void _ready() override; // starts play() once the scene is up
};

// A body in the `player` group with a Health child: what an enemy hunts when there is no real player.
CharacterBody3D *lab_target(double p_health, bool p_capsule = true);

// An action as the keyboard would send it.
void lab_press(const StringName &p_action, bool p_pressed = true);

template <typename T>
Ref<T> lab_load(const String &p_path) {
	return ResourceLoader::get_singleton()->load(p_path);
}

template <typename T = Node>
T *lab_scene(const String &p_path) {
	const Ref<PackedScene> scene = lab_load<PackedScene>(p_path);
	return scene.is_valid() ? Object::cast_to<T>(scene->instantiate()) : nullptr;
}

} // namespace godot

#include "lab_check_native.h"

#include "game_items_native.h"

#include <godot_cpp/classes/box_shape3d.hpp>
#include <godot_cpp/classes/capsule_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

namespace godot {

void LabCheck::_ready() {
	if (!Engine::get_singleton()->is_editor_hint()) {
		callable_mp(this, &LabCheck::begin).call_deferred();
	}
}

void LabCheck::check(bool p_ok, const String &p_what) {
	if (!p_ok) {
		failures.push_back(p_what);
		UtilityFunctions::print(verdict, " FAIL ", p_what);
	}
}

void LabCheck::finish() {
	UtilityFunctions::print(verdict, " ", failures.is_empty() ? String("PASS") : vformat("FAIL (%d)", failures.size()));
	get_tree()->quit(failures.is_empty() ? 0 : 1);
}

StaticBody3D *LabCheck::add_box_body(const Vector3 &p_size, const Vector3 &p_centre, uint32_t p_layer) {
	Ref<BoxShape3D> box;
	box.instantiate();
	box->set_size(p_size);
	CollisionShape3D *shape = memnew(CollisionShape3D);
	shape->set_shape(box);
	shape->set_position(p_centre);
	StaticBody3D *body = memnew(StaticBody3D);
	body->set_collision_layer(p_layer);
	body->add_child(shape);
	add_child(body);
	return body;
}

CharacterBody3D *lab_target(double p_health, bool p_capsule) {
	CharacterBody3D *target = memnew(CharacterBody3D);
	target->set_collision_layer(p_capsule ? 2 : 1);
	target->set_collision_mask(1);
	target->add_to_group("player");
	Health *health = memnew(Health);
	health->set_name("Health");
	health->max_health = p_health;
	target->add_child(health);
	if (p_capsule) {
		Ref<CapsuleShape3D> capsule;
		capsule.instantiate();
		CollisionShape3D *shape = memnew(CollisionShape3D);
		shape->set_shape(capsule);
		shape->set_position(Vector3(0.0, 0.9, 0.0));
		target->add_child(shape);
	}
	return target;
}

void lab_press(const StringName &p_action, bool p_pressed) {
	Ref<InputEventAction> event;
	event.instantiate();
	event->set_action(p_action);
	event->set_pressed(p_pressed);
	Input::get_singleton()->parse_input_event(event);
}

} // namespace godot

#include "npc_native.h"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/collision_object3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

#define BIND_PROP(CLASS, NAME, INFO) \
	ClassDB::bind_method(D_METHOD("get_" #NAME), &CLASS::get_##NAME); \
	ClassDB::bind_method(D_METHOD("set_" #NAME, "value"), &CLASS::set_##NAME); \
	ADD_PROPERTY(INFO, "set_" #NAME, "get_" #NAME);

// ---------------------------------------------------------------------------------------------------------
// Perception

void Perception::_bind_methods() {
	BIND_PROP(Perception, vision_range, PropertyInfo(Variant::FLOAT, "vision_range"))
	BIND_PROP(Perception, vision_angle_deg, PropertyInfo(Variant::FLOAT, "vision_angle_deg"))
	BIND_PROP(Perception, eye_height, PropertyInfo(Variant::FLOAT, "eye_height"))
	BIND_PROP(Perception, target_height, PropertyInfo(Variant::FLOAT, "target_height"))
	BIND_PROP(Perception, line_of_sight_mask, PropertyInfo(Variant::INT, "line_of_sight_mask", PROPERTY_HINT_LAYERS_3D_PHYSICS))
	ClassDB::bind_method(D_METHOD("can_see", "target"), &Perception::can_see);
	ClassDB::bind_method(D_METHOD("can_hear", "target"), &Perception::can_hear);
}

bool Perception::can_see(Node3D *p_target) {
	Node3D *body = Object::cast_to<Node3D>(get_parent());
	if (body == nullptr || p_target == nullptr) {
		return false;
	}
	const Vector3 to_target = p_target->get_global_position() - body->get_global_position();
	if ((double)to_target.length() > vision_range) {
		return false;
	}
	const Vector3 forward = -body->get_global_transform().basis.get_column(2);
	const Vector3 flat_dir = Vector3(to_target.x, 0.0f, to_target.z).normalized();
	if ((double)forward.angle_to(flat_dir) * 180.0 / Math_PI > vision_angle_deg * 0.5) {
		return false;
	}
	const Vector3 eye_pos = body->get_global_position() + Vector3(0, (real_t)eye_height, 0);
	const Vector3 target_pos = p_target->get_global_position() + Vector3(0, (real_t)target_height, 0);
	Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(eye_pos, target_pos, (uint32_t)line_of_sight_mask);
	if (CollisionObject3D *collider = Object::cast_to<CollisionObject3D>(body)) {
		TypedArray<RID> excluded;
		excluded.push_back(collider->get_rid());
		query->set_exclude(excluded);
	}
	return body->get_world_3d()->get_direct_space_state()->intersect_ray(query).is_empty();
}

bool Perception::can_hear(Node3D *p_target) {
	Node3D *body = Object::cast_to<Node3D>(get_parent());
	if (body == nullptr || p_target == nullptr || !p_target->has_method("noise_radius")) {
		return false;
	}
	const double noise = (double)p_target->call("noise_radius");
	if (noise <= 0.0) {
		return false;
	}
	return (double)body->get_global_position().distance_to(p_target->get_global_position()) <= noise;
}

// ---------------------------------------------------------------------------------------------------------
// NPCController

void NPCController::_bind_methods() {
	BIND_ENUM_CONSTANT(FRIENDLY);
	BIND_ENUM_CONSTANT(NEUTRAL);
	BIND_ENUM_CONSTANT(SUSPICIOUS);
	BIND_ENUM_CONSTANT(HOSTILE);
	BIND_ENUM_CONSTANT(IDLE);
	BIND_ENUM_CONSTANT(PATROL);
	BIND_ENUM_CONSTANT(INVESTIGATE);
	BIND_ENUM_CONSTANT(CHASE);
	BIND_ENUM_CONSTANT(ATTACK);
	BIND_ENUM_CONSTANT(SEARCH);
	BIND_ENUM_CONSTANT(FLEE);
	ADD_SIGNAL(MethodInfo("disposition_changed", PropertyInfo(Variant::INT, "previous"), PropertyInfo(Variant::INT, "current")));
	ADD_SIGNAL(MethodInfo("behavior_changed", PropertyInfo(Variant::INT, "previous"), PropertyInfo(Variant::INT, "current")));
	BIND_PROP(NPCController, initial_disposition, PropertyInfo(Variant::INT, "initial_disposition", PROPERTY_HINT_ENUM, "Friendly,Neutral,Suspicious,Hostile"))
	BIND_PROP(NPCController, initial_behavior, PropertyInfo(Variant::INT, "initial_behavior", PROPERTY_HINT_ENUM, "Idle,Patrol,Investigate,Chase,Attack,Search,Flee"))
	ClassDB::bind_method(D_METHOD("get_disposition"), &NPCController::get_disposition);
	ClassDB::bind_method(D_METHOD("set_disposition_value", "value"), &NPCController::set_disposition_value);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "disposition", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_disposition_value", "get_disposition");
	ClassDB::bind_method(D_METHOD("get_behavior"), &NPCController::get_behavior);
	ClassDB::bind_method(D_METHOD("set_behavior_value", "value"), &NPCController::set_behavior_value);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "behavior", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_behavior_value", "get_behavior");
	ClassDB::bind_method(D_METHOD("set_disposition", "value"), &NPCController::set_disposition);
	ClassDB::bind_method(D_METHOD("set_behavior", "value"), &NPCController::set_behavior);
	ClassDB::bind_method(D_METHOD("is_hostile"), &NPCController::is_hostile);
	ClassDB::bind_method(D_METHOD("become_hostile"), &NPCController::become_hostile);
}

void NPCController::_ready() {
	disposition = initial_disposition;
	behavior = initial_behavior;
	if (Node *actor = get_parent()) {
		actor->add_to_group("npcs");
	}
	_update_hostile_group();
}

void NPCController::set_disposition(int p_value) {
	if (p_value < 0 || p_value > HOSTILE || p_value == disposition) {
		return;
	}
	const int previous = disposition;
	disposition = p_value;
	_update_hostile_group();
	emit_signal("disposition_changed", previous, disposition);
}

void NPCController::set_behavior(int p_value) {
	if (p_value < 0 || p_value > FLEE || p_value == behavior) {
		return;
	}
	const int previous = behavior;
	behavior = p_value;
	emit_signal("behavior_changed", previous, behavior);
}

void NPCController::become_hostile() {
	set_disposition(HOSTILE);
}

void NPCController::_update_hostile_group() {
	Node *actor = get_parent();
	if (actor == nullptr) {
		return;
	}
	if (is_hostile()) {
		actor->add_to_group("enemies");
	} else {
		actor->remove_from_group("enemies");
	}
}

// ---------------------------------------------------------------------------------------------------------
// WorldHealthBar

static const double BAR_WIDTH = 0.9;
static const double BAR_HEIGHT = 0.09;

void WorldHealthBar::_bind_methods() {
	BIND_PROP(WorldHealthBar, max_visible_distance, PropertyInfo(Variant::FLOAT, "max_visible_distance"))
	BIND_PROP(WorldHealthBar, damaged_reveal_time, PropertyInfo(Variant::FLOAT, "damaged_reveal_time"))
	ClassDB::bind_method(D_METHOD("_on_health_changed", "current", "max_value"), &WorldHealthBar::_on_health_changed);
	ClassDB::bind_method(D_METHOD("_refresh_current_health"), &WorldHealthBar::_refresh_current_health);
	ClassDB::bind_method(D_METHOD("_on_damaged", "amount"), &WorldHealthBar::_on_damaged);
	ClassDB::bind_method(D_METHOD("_on_died"), &WorldHealthBar::_on_died);
}

void WorldHealthBar::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	_actor = Object::cast_to<Node3D>(get_parent());
	_health = get_parent() != nullptr ? Object::cast_to<Health>(get_parent()->get_node_or_null("Health")) : nullptr;
	_npc_controller = get_parent() != nullptr ? Object::cast_to<NPCController>(get_parent()->get_node_or_null("NPCController")) : nullptr;
	if (_health == nullptr) {
		UtilityFunctions::push_error("WorldHealthBar requires a Health sibling");
		set_process(false);
		return;
	}
	_build_meshes();
	_health->connect("changed", Callable(this, "_on_health_changed"));
	_health->connect("damaged", Callable(this, "_on_damaged"));
	_health->connect("died", Callable(this, "_on_died"));
	call_deferred("_refresh_current_health");
	set_visible(false);
}

void WorldHealthBar::_process(double p_delta) {
	if (_health == nullptr || _actor == nullptr || Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	_damaged_time_left = std::fmax(_damaged_time_left - p_delta, 0.0);
	if (_health->is_dead()) {
		set_visible(false);
		return;
	}
	Node3D *player = Object::cast_to<Node3D>(get_tree()->get_first_node_in_group("player"));
	if (player == nullptr) {
		set_visible(false);
		return;
	}
	Camera3D *camera = get_viewport()->get_camera_3d();
	if (camera != nullptr) {
		look_at(camera->get_global_position(), Vector3(0, 1, 0));
	}
	const bool close = (double)_actor->get_global_position().distance_to(player->get_global_position()) <= max_visible_distance;
	bool attacking = false;
	if (_npc_controller != nullptr) {
		attacking = _npc_controller->is_hostile() && _npc_controller->behavior == NPCController::ATTACK;
	} else if (Enemy *enemy = Object::cast_to<Enemy>(_actor)) {
		attacking = enemy->state == Enemy::ATTACK;
	}
	set_visible(close && (attacking || _damaged_time_left > 0.0));
}

void WorldHealthBar::_build_meshes() {
	Ref<QuadMesh> background_mesh;
	background_mesh.instantiate();
	background_mesh->set_size(Vector2((real_t)(BAR_WIDTH + 0.06), (real_t)(BAR_HEIGHT + 0.05)));
	background_mesh->set_material(_make_material(Color(0.035f, 0.04f, 0.045f, 0.94f)));
	MeshInstance3D *background = memnew(MeshInstance3D);
	background->set_mesh(background_mesh);
	background->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	add_child(background);

	_fill_mesh.instantiate();
	_fill_mesh->set_size(Vector2((real_t)BAR_WIDTH, (real_t)BAR_HEIGHT));
	_fill_mesh->set_material(_make_material(Color(1.0f, 0.055f, 0.035f, 1.0f)));
	_fill = memnew(MeshInstance3D);
	_fill->set_position(Vector3(0, 0, 0.006f));
	_fill->set_mesh(_fill_mesh);
	_fill->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	add_child(_fill);
}

Ref<Material> WorldHealthBar::_make_material(const Color &p_color) {
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_albedo(p_color);
	material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	material->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
	return material;
}

void WorldHealthBar::_on_health_changed(double p_current, double p_max_value) {
	_refresh_fill(p_current, p_max_value);
}

void WorldHealthBar::_refresh_current_health() {
	if (_health != nullptr) {
		_refresh_fill(_health->current, _health->max_health);
	}
}

void WorldHealthBar::_on_damaged(double) {
	_damaged_time_left = damaged_reveal_time;
}

void WorldHealthBar::_on_died() {
	set_visible(false);
	set_process(false);
}

void WorldHealthBar::_refresh_fill(double p_current, double p_max_value) {
	if (_fill_mesh.is_null() || _fill == nullptr) {
		return;
	}
	const double ratio = CLAMP(p_current / std::fmax(p_max_value, 0.001), 0.0, 1.0);
	const double width = BAR_WIDTH * ratio;
	_fill_mesh->set_size(Vector2((real_t)std::fmax(width, 0.001), (real_t)BAR_HEIGHT));
	Vector3 position = _fill->get_position();
	position.x = (real_t)(-(BAR_WIDTH - width) * 0.5);
	_fill->set_position(position);
}

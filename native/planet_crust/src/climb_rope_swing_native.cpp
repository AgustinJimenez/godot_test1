#include "climb_rope_swing_native.h"

#include <godot_cpp/classes/capsule_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/geometry3d.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/core/object.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

#define CRS_PROP(VT, N) \
	ClassDB::bind_method(D_METHOD("get_" #N), &ClimbRopeSwing::get_##N); \
	ClassDB::bind_method(D_METHOD("set_" #N, "value"), &ClimbRopeSwing::set_##N); \
	ADD_PROPERTY(PropertyInfo(VT, #N), "set_" #N, "get_" #N);

void ClimbRopeSwing::_bind_methods() {
	CRS_PROP(Variant::FLOAT, length)
	CRS_PROP(Variant::FLOAT, thickness)
	CRS_PROP(Variant::COLOR, color)
	CRS_PROP(Variant::FLOAT, floor_y)
	CRS_PROP(Variant::FLOAT, body_radius)
	CRS_PROP(Variant::BOOL, use_bodies)
	CRS_PROP(Variant::FLOAT, segment_length)
	CRS_PROP(Variant::FLOAT, segment_mass)
	ClassDB::bind_method(D_METHOD("positions"), &ClimbRopeSwing::positions);
	ClassDB::bind_method(D_METHOD("nearest_point", "point"), &ClimbRopeSwing::nearest_point);
	ClassDB::bind_method(D_METHOD("pin", "index", "position"), &ClimbRopeSwing::pin);
	ClassDB::bind_method(D_METHOD("index_for", "distance"), &ClimbRopeSwing::index_for);
	ClassDB::bind_method(D_METHOD("unpin"), &ClimbRopeSwing::unpin);
	ClassDB::bind_integer_constant("ClimbRopeSwing", "", "ROPE_LAYER", (int64_t)ROPE_LAYER);
}

ClimbRopeSwing::ClimbRopeSwing() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	sim_.instantiate();
	mesh_.instantiate();
}

void ClimbRopeSwing::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	add_to_group("rope_swing"); // (it starts on first use: a level sets the position after adding the node)
	set_physics_process(true);
}

// It starts where the node is on first use (a level sets the position after adding the node).
void ClimbRopeSwing::ensure() {
	if (sim_.is_null() || ready_sim_) {
		return;
	}
	ready_sim_ = true;
	instance_ = memnew(MeshInstance3D);
	instance_->set_mesh(mesh_);
	instance_->set_as_top_level(true); // (the tube's vertices are in world space)
	Ref<StandardMaterial3D> material;
	material.instantiate();
	material->set_albedo(color);
	material->set_roughness(0.9f);
	instance_->set_material_override(material);
	add_child(instance_);
	instance_->set_global_transform(Transform3D());
	if (use_bodies) {
		build_chain();
		sim_->sync_from_bodies();
	} else {
		sim_->setup(get_global_position(), length, std::max((int)(length / 0.25), 6));
	}
	rebuild();
}

// The chain: a fixed anchor, `segments` capsule bodies hanging under it, a ball joint at the top of each.
void ClimbRopeSwing::build_chain() {
	const int count = std::max((int)std::round(length / segment_length), 2);
	const double seg = length / (double)count;
	anchor_body_ = memnew(StaticBody3D);
	anchor_body_->set_as_top_level(true);
	anchor_body_->set_collision_layer(0);
	anchor_body_->set_collision_mask(0);
	add_child(anchor_body_);
	anchor_body_->set_global_position(get_global_position());
	PhysicsBody3D *above = anchor_body_;
	for (int i = 0; i < count; i++) {
		RigidBody3D *body = memnew(RigidBody3D);
		body->set_as_top_level(true);
		body->set_mass((real_t)segment_mass);
		body->set_linear_damp((real_t)0.4);
		body->set_angular_damp((real_t)4.0);
		body->set_collision_layer(ROPE_LAYER);
		body->set_collision_mask(1);
		body->set_can_sleep(true); // (a rope nobody touches sleeps: no cost; the climb and the push wake it)
		CollisionShape3D *shape = memnew(CollisionShape3D);
		Ref<CapsuleShape3D> capsule;
		capsule.instantiate();
		capsule->set_radius((real_t)(thickness + 0.01));
		capsule->set_height((real_t)std::max(seg, (double)capsule->get_radius() * 2.0 + 0.01));
		shape->set_shape(capsule);
		body->add_child(shape);
		add_child(body);
		body->set_global_position(get_global_position() - Vector3(0, 1, 0) * (real_t)(seg * ((double)i + 0.5)));
		PinJoint3D *joint = memnew(PinJoint3D);
		add_child(joint);
		joint->set_global_position(get_global_position() - Vector3(0, 1, 0) * (real_t)(seg * (double)i));
		joint->set_node_a(joint->get_path_to(above));
		joint->set_node_b(joint->get_path_to(body));
		segments_.push_back(body);
		above = body;
	}
	PackedInt64Array ids;
	for (RigidBody3D *body : segments_) {
		ids.push_back((int64_t)body->get_instance_id());
	}
	sim_->set_bodies(ids, seg); // (the loops over the bodies (the push, the node positions) are native)
}

PackedVector3Array ClimbRopeSwing::positions() {
	ensure();
	return sim_.is_valid() ? sim_->positions() : PackedVector3Array();
}

Dictionary ClimbRopeSwing::nearest_point(const Vector3 &p_point) {
	ensure();
	if (sim_.is_valid()) {
		return sim_->nearest(p_point);
	}
	Dictionary fallback;
	fallback["index"] = 0;
	fallback["position"] = get_global_position();
	fallback["distance"] = 1e9;
	return fallback;
}

void ClimbRopeSwing::pin(int p_index, const Vector3 &p_position) {
	pin_ = p_index;
	pin_position_ = p_position;
}

int ClimbRopeSwing::index_for(double p_distance) const {
	const int count = use_bodies ? std::max((int)segments_.size(), (int)std::round(length / segment_length)) : std::max((int)(length / 0.25), 6) - 1;
	const double seg = length / (double)std::max(count, 1);
	return std::clamp((int)std::round(p_distance / seg), 1, std::max(count - 1, 1));
}

void ClimbRopeSwing::unpin() {
	pin_ = -1;
}

void ClimbRopeSwing::_physics_process(double p_delta) {
	if (Engine::get_singleton()->is_editor_hint() || sim_.is_null()) {
		return;
	}
	ensure();
	Node3D *player = Object::cast_to<Node3D>(ObjectDB::get_instance(player_id_));
	if (player == nullptr) {
		player = Object::cast_to<Node3D>(get_tree()->get_first_node_in_group("player")); // (looked up once, not per frame)
		player_id_ = player != nullptr ? player->get_instance_id() : ObjectID();
	}
	if (use_bodies) {
		if (player != nullptr) {
			sim_->push_by(player->get_global_position(), body_radius, 250.0, hand_segment_, 1); // (a gentle force out of the body's capsule: the rope does not collide with it)
		}
		follow_pin();
		if (pin_ >= 0) {
			sim_->wake_all(); // (the hands drag the chain: it must not sleep)
		}
		if (pin_ < 0 && !sim_->any_awake() && asleep_drawn_) {
			return; // (asleep and drawn: nothing to rebuild)
		}
		asleep_drawn_ = !sim_->any_awake();
		sim_->sync_from_bodies();
	} else {
		const Vector3 feet = player != nullptr ? player->get_global_position() : Vector3();
		sim_->step(p_delta, pin_, pin_position_, player != nullptr, feet + Vector3(0, 1, 0) * (real_t)0.4, feet + Vector3(0, 1, 0) * (real_t)1.4, body_radius, floor_y, 9.8);
	}
	rebuild();
}

// While the climb holds the rope: a kinematic body at the hands, joined to the segment there; it goes with the hands, the joint drags the chain.
void ClimbRopeSwing::follow_pin() {
	if (pin_ < 0) {
		if (hand_joint_ != nullptr) {
			remove_child(hand_joint_);
			hand_joint_->queue_free();
			remove_child(hand_body_);
			hand_body_->queue_free();
			hand_joint_ = nullptr;
			hand_body_ = nullptr;
			hand_segment_ = -1;
		}
		return;
	}
	if (segments_.empty()) {
		return;
	}
	const int segment = std::clamp(pin_, 0, (int)segments_.size() - 1);
	if (hand_joint_ == nullptr || segment != hand_segment_) {
		if (hand_joint_ != nullptr) {
			remove_child(hand_joint_); // (out of the world at once: queue_free alone leaves the old joint pulling for a tick beside the new one)
			hand_joint_->queue_free();
		}
		RigidBody3D *body = segments_[segment];
		const double half = length / (double)std::max((int)segments_.size(), 1) * 0.5;
		const Vector3 axis_y = body->get_global_basis().get_column(1);
		const Vector3 on_axis = Geometry3D::get_singleton()->get_closest_point_to_segment(pin_position_, body->get_global_position() - axis_y * (real_t)half, body->get_global_position() + axis_y * (real_t)half);
		pin_offset_ = on_axis - pin_position_; // (the hands first touched the rope up to a metre from where its segment is now: the joint holds the rope's own axis there, the hand body slides onto the hands)
		pin_age_ = 0.0;
		if (hand_body_ == nullptr) {
			hand_body_ = memnew(AnimatableBody3D);
			hand_body_->set_as_top_level(true);
			hand_body_->set_collision_layer(0);
			hand_body_->set_collision_mask(0);
			hand_body_->set_sync_to_physics(true);
			hand_body_->set_position(on_axis); // (top level: the position is the world one; set BEFORE it enters the scene, or the physics still has the body at the origin when the joint takes its anchor from it)
			add_child(hand_body_);
		} else {
			hand_body_->set_global_position(on_axis);
		}
		hand_joint_ = memnew(PinJoint3D);
		add_child(hand_joint_);
		hand_joint_->set_global_position(on_axis);
		hand_joint_->set_node_a(hand_joint_->get_path_to(hand_body_));
		hand_joint_->set_node_b(hand_joint_->get_path_to(segments_[segment]));
		hand_segment_ = segment;
	}
	pin_age_ += get_physics_process_delta_time();
	hand_body_->set_global_position(pin_position_ + pin_offset_ * (real_t)std::clamp(1.0 - pin_age_ / 0.35, 0.0, 1.0));
}

void ClimbRopeSwing::rebuild() {
	const Dictionary tube = sim_->tube(thickness, 6);
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = tube["vertices"];
	arrays[Mesh::ARRAY_NORMAL] = tube["normals"];
	arrays[Mesh::ARRAY_INDEX] = tube["indices"];
	mesh_->clear_surfaces();
	mesh_->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
}

// LabTeleportPad: a glowing circle in the ground with a floating label. Step on it and the lab character is moved next to its partner pad (`target`), which stands
// in another area. The partner is locked for a moment so the arrival does not send the character straight back.
//
// LabJointFlash: a live debug view. A leg joint (hip, knee, ankle) whose FINAL pose turns in one frame by more than the animation itself does (its largest
// per-frame turn over the last WINDOW frames times MARGIN) flashes a red sphere that fades out. Turns are in skeleton space, so the body moving or turning never
// counts. Headless: prints instead.

#include "lab_station_native.h"
#include "lab_station_util.h"

#include <godot_cpp/classes/area3d.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/cylinder_shape3d.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/label3d.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/torus_mesh.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;

namespace {
const double PAD_RADIUS = 1.6;
const double LOCK_SECONDS = 1.5;
const double ARRIVAL_DISTANCE = 4.0; // m from the partner pad's centre, along its +z

const char *FLASH_BODY_ROLES[] = { "Spine", "Spine1", "Spine2", "LeftShoulder", "RightShoulder", "LeftArm", "RightArm" };
const char *FLASH_ROLES[] = { "hip", "knee", "foot" };
const size_t WINDOW = 120, WARMUP_FRAMES = 30;
const double MARGIN = 1.5, FLOOR_DEG = 4.0, TELEPORT_METERS = 0.5;
const double BODY_TURN_DEG = 6.0; // spine / shoulder / arm: no animated reference, an absolute limit
const double FLASH_SECONDS = 1.0, SPHERE_RADIUS = 0.05;

double turn_degrees(const Basis &p_from, const Basis &p_to) {
	// (not Quaternion::angle_to: godot-cpp's does not clamp the acos, and two equal poses gave NaN, which stayed in the window and dropped the limit to its floor)
	const real_t d = p_from.get_rotation_quaternion().dot(p_to.get_rotation_quaternion());
	return Math::rad_to_deg((double)Math::acos(CLAMP(d * d * 2 - 1, (real_t)-1, (real_t)1)));
}
} // namespace

void LabTeleportPad::_bind_methods() {
	ClassDB::bind_method(D_METHOD("lock"), &LabTeleportPad::lock);
	ClassDB::bind_method(D_METHOD("set_label_text", "value"), &LabTeleportPad::set_label_text);
	ClassDB::bind_method(D_METHOD("get_label_text"), &LabTeleportPad::get_label_text);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "label_text"), "set_label_text", "get_label_text");
	ClassDB::bind_method(D_METHOD("set_color", "value"), &LabTeleportPad::set_color);
	ClassDB::bind_method(D_METHOD("get_color"), &LabTeleportPad::get_color);
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "color"), "set_color", "get_color");
	ClassDB::bind_method(D_METHOD("set_target", "value"), &LabTeleportPad::set_target);
	ClassDB::bind_method(D_METHOD("get_target"), &LabTeleportPad::get_target);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "target", PROPERTY_HINT_NODE_TYPE, "Node3D"), "set_target", "get_target");
	ClassDB::bind_method(D_METHOD("set_arrival_position", "value"), &LabTeleportPad::set_arrival_position);
	ClassDB::bind_method(D_METHOD("get_arrival_position"), &LabTeleportPad::get_arrival_position);
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "arrival_position"), "set_arrival_position", "get_arrival_position");
	ClassDB::bind_method(D_METHOD("set_arrival_yaw", "value"), &LabTeleportPad::set_arrival_yaw);
	ClassDB::bind_method(D_METHOD("get_arrival_yaw"), &LabTeleportPad::get_arrival_yaw);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "arrival_yaw"), "set_arrival_yaw", "get_arrival_yaw");
}

void LabTeleportPad::_ready() {
	Ref<StandardMaterial3D> material = lab::paint(color);
	material->set_feature(BaseMaterial3D::FEATURE_EMISSION, true);
	material->set_emission(color);
	material->set_emission_energy_multiplier(1.5);
	Ref<CylinderMesh> disc_mesh;
	disc_mesh.instantiate();
	disc_mesh->set_top_radius(PAD_RADIUS);
	disc_mesh->set_bottom_radius(PAD_RADIUS);
	disc_mesh->set_height(0.03);
	MeshInstance3D *disc = lab::mesh_node(disc_mesh, material);
	disc->set_position(Vector3(0, 0.016, 0));
	add_child(disc);
	Ref<TorusMesh> ring_mesh;
	ring_mesh.instantiate();
	ring_mesh->set_inner_radius(PAD_RADIUS * 0.96);
	ring_mesh->set_outer_radius(PAD_RADIUS * 1.12);
	MeshInstance3D *ring = lab::mesh_node(ring_mesh, material);
	ring->set_scale(Vector3(1, 0.12, 1));
	ring->set_position(Vector3(0, 0.04, 0));
	add_child(ring);
	// a tall faint beam of light: the pad is seen from far away
	Ref<CylinderMesh> beam_mesh;
	beam_mesh.instantiate();
	beam_mesh->set_top_radius(PAD_RADIUS * 0.85);
	beam_mesh->set_bottom_radius(PAD_RADIUS * 0.85);
	beam_mesh->set_height(12.0);
	beam_mesh->set_cap_top(false);
	beam_mesh->set_cap_bottom(false);
	Ref<StandardMaterial3D> beam_material = lab::paint(Color(color.r, color.g, color.b, 0.16));
	beam_material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	beam_material->set_feature(BaseMaterial3D::FEATURE_EMISSION, true);
	beam_material->set_emission(color);
	beam_material->set_emission_energy_multiplier(0.8);
	beam_material->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
	beam_material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	MeshInstance3D *beam = lab::mesh_node(beam_mesh, beam_material);
	beam->set_position(Vector3(0, 6.0, 0));
	beam->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	add_child(beam);
	Label3D *text = memnew(Label3D);
	text->set_text(label_text);
	text->set_font_size(96);
	text->set_pixel_size(0.01);
	text->set_billboard_mode(BaseMaterial3D::BILLBOARD_ENABLED);
	text->set_modulate(color);
	text->set_outline_size(24);
	text->set_position(Vector3(0, 3.2, 0));
	text->set_draw_flag(Label3D::FLAG_DISABLE_DEPTH_TEST, true);
	add_child(text);
	Area3D *area = memnew(Area3D);
	area->set_collision_layer(0);
	area->set_collision_mask(2); // (the player lives on layer 2)
	Ref<CylinderShape3D> cylinder;
	cylinder.instantiate();
	cylinder->set_radius(PAD_RADIUS);
	cylinder->set_height(2.0);
	CollisionShape3D *shape = lab::shape_node(cylinder);
	shape->set_position(Vector3(0, 1.0, 0));
	area->add_child(shape);
	add_child(area);
	area->connect("body_entered", callable_mp(this, &LabTeleportPad::on_body_entered));
}

void LabTeleportPad::_physics_process(double p_delta) {
	lock_left = std::max(lock_left - p_delta, 0.0);
}

void LabTeleportPad::lock() {
	lock_left = LOCK_SECONDS;
}

void LabTeleportPad::on_body_entered(Node *p_body) {
	if (lock_left > 0.0 || target == nullptr || p_body == nullptr || !p_body->is_class("Player")) {
		return;
	}
	Node3D *player = Object::cast_to<Node3D>(p_body);
	if ((bool)player->call("is_stunned")) {
		return;
	}
	target->call("lock");
	lock_left = LOCK_SECONDS;
	if (has_arrival) {
		player->set_global_position(arrival_position);
		player->set("velocity", Vector3());
		player->set_rotation(Vector3(0, arrival_yaw, 0));
		return;
	}
	player->set_global_position(target->get_global_position() + Vector3(0.0, 0.3, ARRIVAL_DISTANCE));
	player->set("velocity", Vector3());
	player->set_rotation(Vector3(0, Math_PI, 0)); // (faces the pad it arrived beside)
}

void LabJointFlash::_bind_methods() {
	ClassDB::bind_method(D_METHOD("setup", "modifier", "skeleton"), &LabJointFlash::setup);
	ClassDB::bind_method(D_METHOD("get_flash_count"), &LabJointFlash::get_flash_count);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "flash_count"), "", "get_flash_count");
}

LabJointFlash *LabJointFlash::setup(Object *p_modifier, Skeleton3D *p_skeleton) {
	modifier = p_modifier;
	skeleton = p_skeleton;
	set_as_top_level(true);
	return this;
}

void LabJointFlash::_process(double p_delta) {
	if (modifier == nullptr || !(bool)modifier->get("enabled")) {
		return;
	}
	if (skeleton->get_global_position().distance_to(last_origin) > TELEPORT_METERS) {
		animated_previous.clear(); // a teleport (the checks move the body) is not a joint snap
		animated_turns.clear();
	}
	last_origin = skeleton->get_global_position();
	const Array sides = ((Dictionary)modifier->get("_base")).keys();
	for (int i = 0; i < sides.size(); ++i) {
		for (const char *role : FLASH_ROLES) {
			check(sides[i], role);
		}
	}
	for (const char *role : FLASH_BODY_ROLES) {
		check_body(role);
	}
	for (size_t i = 0; i < flashes.size();) {
		flashes[i].age += p_delta;
		const double fade = 1.0 - flashes[i].age / FLASH_SECONDS;
		if (fade <= 0.0) {
			flashes[i].node->queue_free();
			flashes.erase(flashes.begin() + i);
			continue;
		}
		Ref<StandardMaterial3D> material = flashes[i].node->get_material_override();
		Color albedo = material->get_albedo();
		albedo.a = fade;
		material->set_albedo(albedo);
		++i;
	}
}

void LabJointFlash::check(const StringName &p_side, const StringName &p_role) {
	const Dictionary legs = modifier->get("_legs");
	const int bone = (int)((Dictionary)legs[p_side])[p_role];
	const Dictionary final_pose = modifier->get("final_pose");
	if (!final_pose.has(bone)) {
		return;
	}
	const String key = String(p_side) + " " + String(p_role);
	const Dictionary base = modifier->get("_base");
	const Basis animated = ((Transform3D)((Dictionary)base[p_side])[p_role]).basis;
	const Transform3D final_world = final_pose[bone];
	const Basis final_local = ((Basis)modifier->get("final_basis")).inverse() * final_world.basis;
	if (animated_previous.count(key) != 0) {
		const double anim_turn = turn_degrees(animated_previous[key], animated);
		const double final_turn = turn_degrees(final_previous[key], final_local);
		std::deque<double> &turns = animated_turns[key];
		turns.push_back(anim_turn);
		if (turns.size() > WINDOW) {
			turns.pop_front();
		}
		const double reference = std::max(FLOOR_DEG, *std::max_element(turns.begin(), turns.end()) * MARGIN);
		if (final_turn > reference && turns.size() > WARMUP_FRAMES) {
			++flash_count;
			if (DisplayServer::get_singleton()->get_name() == "headless") {
				UtilityFunctions::print(vformat("[JointFlash] f%d %s %s turned %.1f deg (animation max %.1f, this frame %.1f)",
						(int64_t)Engine::get_singleton()->get_process_frames(), p_side, p_role, final_turn, reference / MARGIN, anim_turn));
			} else {
				spawn(final_world.origin);
			}
		}
	}
	animated_previous[key] = animated;
	final_previous[key] = final_local;
}

void LabJointFlash::spawn(const Vector3 &p_position) {
	Ref<SphereMesh> mesh;
	mesh.instantiate();
	mesh->set_radius(SPHERE_RADIUS);
	mesh->set_height(SPHERE_RADIUS * 2.0);
	Ref<StandardMaterial3D> material = lab::paint(Color(1.0, 0.1, 0.1, 1.0));
	material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	material->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
	MeshInstance3D *sphere = lab::mesh_node(mesh, material);
	sphere->set_as_top_level(true);
	add_child(sphere);
	sphere->set_global_position(p_position);
	flashes.push_back({ sphere, 0.0 });
}

// Spine, shoulders, upper arms: turned against their parent bone by more than BODY_TURN_DEG.
void LabJointFlash::check_body(const StringName &p_role) {
	Object *body = modifier->get("player_body");
	const int bone = skeleton->find_bone(body->call("resolve_bone_name", p_role));
	const int parent = bone < 0 ? -1 : skeleton->get_bone_parent(bone);
	const Dictionary final_pose = modifier->get("final_pose");
	if (bone < 0 || !final_pose.has(bone) || !final_pose.has(parent)) {
		return;
	}
	const Transform3D pose = final_pose[bone];
	const Basis local = (((Transform3D)final_pose[parent]).affine_inverse() * pose).basis;
	const String key = "body " + String(p_role);
	if (animated_previous.count(key) != 0) {
		const double turned = turn_degrees(animated_previous[key], local);
		if (turned > BODY_TURN_DEG) {
			++flash_count;
			if (DisplayServer::get_singleton()->get_name() == "headless") {
				UtilityFunctions::print(vformat("[JointFlash] f%d body %s turned %.1f deg", (int64_t)Engine::get_singleton()->get_process_frames(), p_role, turned));
			} else {
				spawn(pose.origin);
			}
		}
	}
	animated_previous[key] = local;
}

// LabHitReactions: how the ragdoll reacts to being hit at different speeds and to being thrown into things (the lab puts it at x = 14, z = -40).
// LANES: five dummies side by side (facing -z); a box comes at each along +z at 1.5, 3, 5, 8 and 12 m/s, all arriving together. A hit is Player.hit with an
// impulse proportional to the box's speed; every CYCLE seconds the dummies are put back. CARS (x = +30): three cars at 5, 10 and 18 m/s. BRUTES (x = +48): a
// big enemy charges a dummy at 4 and 8 m/s, a third swings an arm. LAUNCH PAD (x = +16): whoever stands on it CHARGE seconds is thrown into crates and a wall.
// Live: `-- --spawn=hits`. Check: `-- --hit-check` (HIT_RESULT PASS / FAIL): every lane's dummy knocked down and up again, the faster the box the farther the
// dummy goes, the pad throws its dummy at least 3 m, no NaN, no body above MAX_BODY_SPEED, nothing under the floor. `--hit-cam=lanes|cars|brutes|pad`.

#include "lab_station_native.h"
#include "lab_station_util.h"

#include <godot_cpp/classes/animatable_body3d.hpp>
#include <godot_cpp/classes/area3d.hpp>
#include <godot_cpp/classes/capsule_shape3d.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/label3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/physical_bone3d.hpp>
#include <godot_cpp/classes/physics_server3d.hpp>
#include <godot_cpp/classes/rigid_body3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;

namespace {
const double SPEEDS[] = { 1.5, 3.0, 5.0, 8.0, 12.0 };
const int SPEED_COUNT = 5;
const double CAR_SPEEDS[] = { 5.0, 10.0, 18.0 };
const double BRUTE_SPEEDS[] = { 4.0, 8.0 };
const double CAR_X = 30.0, BRUTE_X = 48.0;
const double SWING_SECONDS = 0.5; // the brute's arm turns 160 degrees in this time; it passes straight ahead at HIT_TIME
const double ARM_REACH = 1.5, LANE_SPACING = 3.0;
const double HIT_TIME = 1.8; // s after the start of a cycle at which every box reaches its dummy
const double CYCLE = 10.5;
const double IMPULSE_PER_MS = 45.0; // N s per m/s of the box (a ~45 kg moving mass)
const double LIFT_BASE = 30.0, LIFT_PER_MS = 4.0;
const double PAD_X = 16.0;
const double CHARGE = 1.2; // s on the pad before it throws
const Vector3 LAUNCH(0.0, 450.0, 900.0); // N s: up and towards +z (the crates)
const double MAX_BODY_SPEED = 35.0;
const int64_t CHECK_FRAMES = 1500;
const double MIN_PAD_TRAVEL = 3.0;
const double MONOTONIC_SLACK = 0.5; // m a faster hit may fall short of a slower one (the bodies land differently)

void text3d(Node3D *p_parent, const String &p_text, const Vector3 &p_position, const Color &p_color) {
	Label3D *label = memnew(Label3D);
	label->set_text(p_text);
	label->set_font_size(56);
	label->set_pixel_size(0.006);
	label->set_modulate(p_color);
	label->set_billboard_mode(BaseMaterial3D::BILLBOARD_ENABLED);
	label->set_draw_flag(Label3D::FLAG_DISABLE_DEPTH_TEST, true);
	label->set_position(p_position);
	p_parent->add_child(label);
}

void car_visual(Node3D *p_parent) {
	lab::mesh_box(p_parent, Vector3(1.8, 0.7, 4.2), Vector3(0.0, 0.7, 0.0), Color(0.75, 0.1, 0.1));
	lab::mesh_box(p_parent, Vector3(1.6, 0.6, 2.0), Vector3(0.0, 1.3, -0.3), Color(0.55, 0.7, 0.85));
	lab::mesh_box(p_parent, Vector3(1.5, 0.15, 0.1), Vector3(0.0, 0.8, 2.1), Color(1.0, 1.0, 0.7)); // (the headlights, at the front: +z)
	for (double wheel_x : { -0.95, 0.95 }) {
		for (double wheel_z : { -1.4, 1.4 }) {
			Ref<CylinderMesh> cylinder;
			cylinder.instantiate();
			cylinder->set_top_radius(0.35);
			cylinder->set_bottom_radius(0.35);
			cylinder->set_height(0.25);
			MeshInstance3D *wheel = memnew(MeshInstance3D);
			wheel->set_mesh(cylinder);
			wheel->set_rotation_degrees(Vector3(0, 0, 90.0));
			wheel->set_position(Vector3(wheel_x, 0.35, wheel_z));
			p_parent->add_child(wheel);
		}
	}
}

void brute_visual(Node3D *p_parent, const Color &p_color) { // 2.6 m tall, faces +z
	lab::mesh_box(p_parent, Vector3(1.3, 1.1, 0.7), Vector3(0.0, 1.75, 0.0), p_color);
	lab::mesh_box(p_parent, Vector3(0.6, 0.55, 0.55), Vector3(0.0, 2.55, 0.05), p_color.lightened(0.15));
	lab::mesh_box(p_parent, Vector3(0.4, 1.2, 0.45), Vector3(-0.35, 0.6, 0.0), p_color.darkened(0.2));
	lab::mesh_box(p_parent, Vector3(0.4, 1.2, 0.45), Vector3(0.35, 0.6, 0.0), p_color.darkened(0.2));
	lab::mesh_box(p_parent, Vector3(0.38, 1.0, 0.38), Vector3(0.9, 1.7, 0.1), p_color.lightened(0.05)); // (the far arm hangs)
}

double body_speed(Node3D *p_dummy) {
	double fastest = 0.0;
	Object *ragdoll = p_dummy->get("_ragdoll");
	if (ragdoll != nullptr && (bool)ragdoll->call("is_active")) {
		const Array bodies = ((Dictionary)ragdoll->get("bodies")).values();
		for (int i = 0; i < bodies.size(); ++i) {
			fastest = std::max(fastest, (double)Object::cast_to<PhysicalBone3D>((Object *)bodies[i])->get_linear_velocity().length());
		}
	}
	return fastest;
}

double flat_distance(const Vector3 &p_from, const Vector3 &p_to) {
	return Vector2(p_to.x - p_from.x, p_to.z - p_from.z).length();
}

Array floats(const std::vector<double> &p_values) {
	Array out;
	for (double value : p_values) {
		out.push_back(value);
	}
	return out;
}

void put_back(Node3D *p_dummy, const Vector3 &p_start) {
	p_dummy->set_global_position(p_start);
	p_dummy->set_rotation(Vector3());
	p_dummy->set("velocity", Vector3());
}
} // namespace

void LabHitReactions::_bind_methods() {}

int LabHitReactions::build_steps() const {
	return SPEED_COUNT + 3 + 2 + 1;
}

void LabHitReactions::build(int p_step) {
	if (p_step < SPEED_COUNT) {
		add_lane("box", (p_step - (SPEED_COUNT - 1) * 0.5) * LANE_SPACING, SPEEDS[p_step]);
	} else if (p_step < SPEED_COUNT + 3) {
		add_lane("car", CAR_X + (p_step - SPEED_COUNT - 1.0) * 5.0, CAR_SPEEDS[p_step - SPEED_COUNT]);
	} else if (p_step < SPEED_COUNT + 5) {
		add_lane("brute", BRUTE_X + (p_step - SPEED_COUNT - 3 - 1.0) * 5.0, BRUTE_SPEEDS[p_step - SPEED_COUNT - 3]);
	} else {
		add_lane("swing", BRUTE_X + 5.0, 0.0);
		add_pad();
	}
}

// kinds: "box", "car", "brute" (a charging big enemy), "swing" (a big enemy standing in front of its dummy that swings an arm; its speed is the fist's).
void LabHitReactions::add_lane(const String &p_kind, double p_x, double p_speed) {
	const bool swing = p_kind == "swing";
	Lane lane;
	lane.dummy = make_dummy();
	lane.dummy->set_global_position(get_global_position() + Vector3(p_x, 0.3, 0.0));
	lane.dummy->set_rotation(Vector3()); // (faces -z: towards the boxes)
	lane.impulse_per_ms = IMPULSE_PER_MS;
	lane.lift_base = LIFT_BASE;
	lane.lift_per_ms = LIFT_PER_MS;
	AnimatableBody3D *body = memnew(AnimatableBody3D);
	body->set_sync_to_physics(true);
	Area3D *area = memnew(Area3D); // a little bigger than what hits: the hit
	area->set_collision_mask(2);
	CollisionShape3D *shape = memnew(CollisionShape3D);
	CollisionShape3D *area_shape = memnew(CollisionShape3D);
	String title;
	if (p_kind == "box") {
		const Vector3 size(0.9, 0.9, 0.9);
		shape->set_shape(lab::box_shape(size));
		area_shape->set_shape(lab::box_shape(size + Vector3(0.2, 0.2, 0.2)));
		lab::mesh_box(body, size, Vector3(), Color(0.95, 0.5, 0.1).lerp(Color(0.85, 0.1, 0.1), Math::clamp(p_speed / 12.0, 0.0, 1.0)));
		body->set_position(Vector3(p_x, 0.45, 0.0));
		title = vformat("%.1f m/s", p_speed);
	} else if (p_kind == "car") {
		const Vector3 size(1.8, 1.0, 4.2);
		shape->set_shape(lab::box_shape(size));
		shape->set_position(Vector3(0.0, 0.7, 0.0));
		area_shape->set_shape(lab::box_shape(size + Vector3(0.3, 0.2, 0.3)));
		area_shape->set_position(shape->get_position());
		car_visual(body);
		body->set_position(Vector3(p_x, 0.0, 0.0));
		lane.impulse_per_ms = 70.0;
		lane.lift_base = 60.0;
		lane.lift_per_ms = 8.0;
		lane.offset_z = -2.1; // (the body's centre is half a car behind its bumper)
		title = vformat("CAR %.0f km/h", p_speed * 3.6);
	} else {
		Ref<CapsuleShape3D> capsule;
		capsule.instantiate();
		capsule->set_radius(0.55);
		capsule->set_height(2.5);
		shape->set_shape(capsule);
		shape->set_position(Vector3(0.0, 1.25, 0.0));
		if (!swing) {
			Ref<CapsuleShape3D> area_capsule;
			area_capsule.instantiate();
			area_capsule->set_radius(0.75);
			area_capsule->set_height(2.6);
			area_shape->set_shape(area_capsule);
			area_shape->set_position(shape->get_position());
			brute_visual(body, Color(0.35, 0.45, 0.3));
			body->set_position(Vector3(p_x, 0.0, 0.0));
			lane.impulse_per_ms = 80.0;
			lane.lift_base = 70.0;
			lane.lift_per_ms = 10.0;
			lane.offset_z = -0.7;
			title = vformat("BRUTE charge %.0f m/s", p_speed);
		} else {
			brute_visual(body, Color(0.5, 0.3, 0.3));
			body->set_rotation(Vector3(0.0, Math::deg_to_rad(-90.0), 0.0)); // (faces -x: the dummy is at its left; the fist throws it along +z)
			body->set_position(Vector3(p_x + 1.7, 0.0, 0.0));
			Node3D *arm = memnew(Node3D); // the arm: pivots at the shoulder, turns about y; its area is the fist
			arm->set_name("Arm");
			arm->set_position(Vector3(0.0, 2.0, 0.0));
			lab::mesh_box(arm, Vector3(0.4, 0.4, ARM_REACH), Vector3(0.0, 0.0, ARM_REACH * 0.5), Color(0.6, 0.35, 0.35));
			area_shape->set_shape(lab::box_shape(Vector3(0.7, 0.9, 0.8)));
			area_shape->set_position(Vector3(0.0, -0.2, ARM_REACH - 0.1));
			arm->add_child(area);
			body->add_child(arm);
			lane.impulse_per_ms = 60.0;
			lane.lift_base = 100.0;
			lane.lift_per_ms = 0.0;
			title = "BRUTE swings an arm";
		}
	}
	if (!swing) {
		body->add_child(area);
	}
	area->add_child(area_shape);
	if (swing) { // (the standing brute is solid; the moving hitters are only a hit area: a solid box arriving inside the ragdoll's limbs throws them like an explosion)
		body->add_child(shape);
	} else {
		memdelete(shape);
	}
	add_child(body);
	text3d(this, title, Vector3(p_x, (p_kind == "brute" || swing) ? 3.3 : 2.5, 0.0), Color(1.0, 0.85, 0.5));
	lane.kind = p_kind;
	lane.start = get_global_position() + Vector3(p_x, 0.3, 0.0);
	lane.speed = swing ? 8.4 : p_speed;
	lane.x = p_x;
	lane.body = body;
	lane.shapes.push_back(area_shape);
	const int64_t index = (int64_t)lanes.size();
	lanes.push_back(lane);
	area->connect("body_entered", callable_mp(this, &LabHitReactions::on_touched).bind(index));
	lane.dummy->connect("stunned", callable_mp(this, &LabHitReactions::on_lane_stunned).bind(index));
	lane.dummy->connect("staggered", callable_mp(this, &LabHitReactions::on_lane_staggered).bind(index));
	lane.dummy->connect("recovered_from_stun", callable_mp(this, &LabHitReactions::on_lane_recovered).bind(index));
	place_hitter(lanes.back());
}

// Where the hitter is at this moment of the cycle (analytic: a sync_to_physics body's position lags, so velocities are not taken from it).
void LabHitReactions::place_hitter(Lane &p_lane) {
	if (p_lane.kind == "swing") {
		Node3D *arm = p_lane.body->get_node<Node3D>("Arm");
		const double progress = Math::clamp((cycle_t - (HIT_TIME - SWING_SECONDS * 100.0 / 160.0)) / SWING_SECONDS, 0.0, 1.0);
		Vector3 rotation = arm->get_rotation();
		rotation.y = Math::deg_to_rad(Math::lerp(-100.0, 60.0, progress));
		arm->set_rotation(rotation);
		return;
	}
	Vector3 position = p_lane.body->get_position();
	position.z = -p_lane.speed * (HIT_TIME - cycle_t) + p_lane.offset_z;
	p_lane.body->set_position(position);
}

void LabHitReactions::on_touched(Node *p_body, int64_t p_index) {
	Lane &lane = lanes[p_index];
	if (!started) {
		return;
	}
	if (p_body != lane.dummy || (bool)lane.dummy->call("is_stunned") || lane.spent) {
		return;
	}
	lane.spent = true;
	const double speed = lane.speed;
	const Vector3 impulse = Vector3(0.0, 0.0, 1.0) * (real_t)speed * (real_t)lane.impulse_per_ms + Vector3(0.0, lane.lift_base + lane.lift_per_ms * speed, 0.0);
	lane.dummy->call("hit", impulse, Math::clamp(1.5 + speed * 0.25, 1.5, 4.5)); // (a small blow only staggers it, a hard one is the ragdoll)
	for (Node *hit_shape : lane.shapes) {
		hit_shape->set_deferred("disabled", true); // (the hitter goes on through: a kinematic body that stopped would be a wall)
	}
}

void LabHitReactions::on_lane_stunned(const Vector3 &p_impulse, int64_t p_index) {
	++lanes[p_index].stuns;
}

void LabHitReactions::on_lane_staggered(const Vector3 &p_velocity, int64_t p_index) {
	++lanes[p_index].staggers;
}

void LabHitReactions::on_lane_recovered(int64_t p_index) {
	++lanes[p_index].recoveries;
}

void LabHitReactions::on_pad_stunned(const Vector3 &p_impulse) {
	++pad.stuns;
}

void LabHitReactions::on_pad_recovered() {
	++pad.recoveries;
	pad.state = "getting_up";
	pad.timer = 99.0;
}

void LabHitReactions::on_pad_got_up() {
	pad.state = "rest";
	pad.timer = 1.5;
}

void LabHitReactions::add_pad() {
	const double x = PAD_X;
	StaticBody3D *slab = lab::static_box(this, Vector3(1.8, 0.12, 1.8), Vector3(x, 0.06, 0.0), Color(0.15, 0.7, 0.8));
	pad.material = Object::cast_to<MeshInstance3D>(slab->get_child(1))->get_material_override();
	pad.material->set_feature(BaseMaterial3D::FEATURE_EMISSION, true);
	pad.material->set_emission(Color(1.0, 0.45, 0.1));
	pad.material->set_emission_energy_multiplier(0.0);
	Area3D *area = memnew(Area3D);
	area->set_collision_mask(2);
	area->add_child(lab::shape_node(lab::box_shape(Vector3(1.6, 0.8, 1.6))));
	area->set_position(Vector3(x, 0.5, 0.0));
	add_child(area);
	text3d(this, "LAUNCH PAD: stand here", Vector3(x, 2.6, 0.0), Color(0.5, 0.95, 1.0));
	// the targets: a heap of crates and a wall
	lab::static_box(this, Vector3(6.0, 3.0, 0.4), Vector3(x, 1.5, 12.0), Color(0.5, 0.5, 0.58));
	for (int row = 0; row < 3; ++row) {
		for (int column = 0; column < 4 - row; ++column) {
			RigidBody3D *crate = memnew(RigidBody3D);
			crate->set_mass(6.0);
			crate->set_collision_layer(1);
			const Vector3 size(0.55, 0.55, 0.55);
			crate->add_child(lab::shape_node(lab::box_shape(size)));
			lab::mesh_box(crate, size, Vector3(), (row + column) % 2 == 0 ? Color(0.72, 0.52, 0.3) : Color(0.62, 0.44, 0.26));
			crate->set_position(Vector3(x + (column - (3 - row) * 0.5) * 0.6, 0.28 + 0.57 * row, 8.5));
			add_child(crate);
			crates.push_back({ crate, crate->get_global_transform(), 0.0 });
		}
	}
	pad.dummy = make_dummy();
	pad.dummy->set_global_position(get_global_position() + Vector3(x, 0.2, 0.0));
	pad.dummy->set_rotation(Vector3());
	pad.start = get_global_position() + Vector3(x, 0.2, 0.0);
	pad.area = area;
	has_pad = true;
	pad.dummy->connect("stunned", callable_mp(this, &LabHitReactions::on_pad_stunned));
	pad.dummy->connect("recovered_from_stun", callable_mp(this, &LabHitReactions::on_pad_recovered));
	pad.dummy->connect("got_up", callable_mp(this, &LabHitReactions::on_pad_got_up));
}

void LabHitReactions::reset_crates() {
	PhysicsServer3D *physics = PhysicsServer3D::get_singleton();
	for (Crate &crate : crates) {
		const RID rid = Object::cast_to<RigidBody3D>(crate.body)->get_rid();
		physics->body_set_state(rid, PhysicsServer3D::BODY_STATE_TRANSFORM, crate.home);
		physics->body_set_state(rid, PhysicsServer3D::BODY_STATE_LINEAR_VELOCITY, Vector3());
		physics->body_set_state(rid, PhysicsServer3D::BODY_STATE_ANGULAR_VELOCITY, Vector3());
		crate.moved = 0.0;
	}
}

void LabHitReactions::_physics_process(double p_delta) {
	if (!has_pad) { // (still being built one lane per frame)
		return;
	}
	update_view_camera();
	if (!watched_near() && !any_stunned()) { // (nobody is near: the cycle waits until the character comes back; a fall that has started is let finish)
		return;
	}
	started = true;
	++frame;
	cycle_t += p_delta;
	if (cycle_t >= CYCLE) {
		cycle_t -= CYCLE;
		for (Lane &lane : lanes) {
			lane.spent = false;
			lane.pending_reset = true;
			for (Node *lane_shape : lane.shapes) {
				lane_shape->set("disabled", false);
			}
		}
	}
	PackedStringArray text;
	for (Lane &lane : lanes) {
		place_hitter(lane);
		if (lane.pending_reset && !(bool)lane.dummy->call("is_stunned")) {
			lane.pending_reset = false;
			put_back(lane.dummy, lane.start);
			lane.travel = 0.0;
			lane.peak = 0.0;
		}
		measure(lane.dummy);
		lane.travel = std::max(lane.travel, flat_distance(lane.start, lane.dummy->get_global_position()));
		lane.peak = std::max(lane.peak, body_speed(lane.dummy));
		text.append(vformat("%s %.1f: %.1f m", lane.kind, lane.speed, lane.travel));
	}
	step_pad(p_delta);
	text.append(vformat("pad: %.1f m", pad.travel));
	label->set_text("HIT REACTIONS (x = 100, z = 10)   how far each hit throws the dummy:   " + String("   ").join(text));
	if (checking) {
		judge();
	}
}

bool LabHitReactions::any_stunned() const {
	for (const Lane &lane : lanes) {
		if ((bool)lane.dummy->call("is_stunned")) {
			return true;
		}
	}
	return has_pad && (bool)pad.dummy->call("is_stunned");
}

void LabHitReactions::step_pad(double p_delta) {
	Node3D *on_pad = nullptr;
	const TypedArray<Node3D> bodies = Object::cast_to<Area3D>(pad.area)->get_overlapping_bodies();
	for (int i = 0; i < bodies.size(); ++i) {
		Node3D *body = Object::cast_to<Node3D>((Object *)bodies[i]);
		if (body->is_class("Player") && !(bool)body->call("is_stunned")) {
			on_pad = body;
		}
	}
	if (pad.time < 0.0) {
		pad.time = std::min(pad.time + p_delta, 0.0);
	} else if (on_pad != nullptr) {
		pad.time += p_delta;
		if (pad.time >= CHARGE) {
			on_pad->call("stun", LAUNCH, 4.5);
			pad.time = -1.0;
		}
	} else {
		pad.time = std::max(pad.time - 2.0 * p_delta, 0.0);
	}
	pad.material->set_emission_energy_multiplier(Math::clamp(pad.time / CHARGE, 0.0, 1.0) * 3.0);
	if (pad.state == "rest") {
		pad.timer -= p_delta;
		if (pad.timer <= 0.0) {
			put_back(pad.dummy, pad.start);
			reset_crates();
			pad.state = "stand";
			pad.travel = 0.0;
			pad.peak_height = 0.0;
		}
	}
	measure(pad.dummy);
	pad.travel = std::max(pad.travel, flat_distance(pad.start, pad.dummy->get_global_position()));
	pad.peak_height = std::max(pad.peak_height, (double)pad.dummy->get_global_position().y);
	for (Crate &crate : crates) {
		crate.moved = std::max(crate.moved, (double)(crate.body->get_global_position() - crate.home.origin).length());
	}
}

// The farthest each lane's dummy went in each cycle is kept (the label shows the current cycle's); the check compares the best of the cycles.
void LabHitReactions::judge() {
	best_travel.resize(lanes.size(), 0.0);
	best_peak.resize(lanes.size(), 0.0);
	for (size_t index = 0; index < lanes.size(); ++index) {
		best_travel[index] = std::max(best_travel[index], lanes[index].travel);
		best_peak[index] = std::max(best_peak[index], lanes[index].peak);
	}
	best_pad = std::max(best_pad, pad.travel);
	for (const Crate &crate : crates) {
		best_crate = std::max(best_crate, crate.moved);
	}
	if (!verdict.is_empty() || frame < CHECK_FRAMES) {
		return;
	}
	PackedStringArray problems;
	std::map<String, size_t> previous; // kind -> the previous (slower) lane of that kind: the faster the hit, the farther the dummy goes
	for (size_t index = 0; index < lanes.size(); ++index) {
		const Lane &lane = lanes[index];
		if (lane.stuns == 0 && lane.staggers > 0) { // (a small blow: it staggered and kept its feet)
		} else if (lane.recoveries < 1) {
			problems.append(vformat("%s %.1f: knocked down %d, got up %d, staggered %d", lane.kind, lane.speed, lane.stuns, lane.recoveries, lane.staggers));
		}
		if (lane.kind != "swing") {
			if (previous.count(lane.kind) != 0 && best_travel[index] < best_travel[previous[lane.kind]] - MONOTONIC_SLACK) {
				const size_t other = previous[lane.kind];
				problems.append(vformat("%s at %.1f m/s threw the dummy %.1f m, less than the %.1f m/s one (%.1f m)", lane.kind, lane.speed, best_travel[index], lanes[other].speed, best_travel[other]));
			}
			previous[lane.kind] = index;
		} else if (best_travel[index] < 1.0) {
			problems.append(vformat("the arm swing threw its dummy only %.1f m", best_travel[index]));
		}
	}
	if (best_travel[SPEED_COUNT - 1] < 2.0) {
		problems.append(vformat("the fastest box threw its dummy only %.1f m", best_travel[SPEED_COUNT - 1]));
	}
	if (best_pad < MIN_PAD_TRAVEL || pad.stuns < 1) {
		problems.append(vformat("the launch pad threw its dummy %.1f m (stuns %d)", best_pad, pad.stuns));
	}
	if (nan) {
		problems.append("NaN");
	}
	if (fastest > MAX_BODY_SPEED) {
		problems.append(vformat("explosion %.1f m/s", fastest));
	}
	if (lowest < -1.0) {
		problems.append(vformat("a dummy went through the floor (y=%.1f)", lowest));
	}
	UtilityFunctions::print("HIT_PEAK_SPEEDS ", floats(best_peak));
	UtilityFunctions::print(vformat("HIT_DETAIL travel=%s pad=%.1f m crate_moved=%.1f m fastest_body=%.1f m/s", floats(best_travel), best_pad, best_crate, fastest));
	finish(problems, "HIT");
}

// `-- --hit-cam=lanes|pad|cars|brutes`: a camera of its own (the lab's follows the lab character), for the recordings.
void LabHitReactions::update_view_camera() {
	String mode;
	for (const String &arg : OS::get_singleton()->get_cmdline_user_args()) {
		if (arg.begins_with("--hit-cam=")) {
			mode = arg.trim_prefix("--hit-cam=");
		}
	}
	if (mode.is_empty()) {
		return;
	}
	Vector3 eye(-9.0, 3.4, -4.5), target(0.0, 1.0, 4.0);
	if (mode == "pad") {
		eye = Vector3(PAD_X + 9.5, 2.6, 5.5);
		target = Vector3(PAD_X, 1.3, 5.5);
	} else if (mode == "cars") {
		eye = Vector3(CAR_X - 10.0, 3.8, -5.0);
		target = Vector3(CAR_X, 1.0, 5.0);
	} else if (mode == "brutes") {
		eye = Vector3(BRUTE_X - 10.0, 4.0, -5.0);
		target = Vector3(BRUTE_X + 2.0, 1.2, 4.0);
	}
	set_camera(eye, target);
}

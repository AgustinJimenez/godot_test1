// LabStunCourse: two platforms with pillars that slide across them and a bar that sweeps round (the lab puts it at x = 62, z = 55, far from the foot IK lanes).
// A cylinder that hits the character stuns it (Player.stun): the body goes ragdoll for a few seconds, then gets up.
// Live: `-- --spawn=stun` puts the character at the start of the course.
// Check: `godot --headless --fixed-fps 60 --quit-after 3000 ... -- --stun-check` puts the character on the sweeper's platform; the bar comes round and hits it,
// and the check judges the stun, the ragdoll and the recovery (STUN_RESULT PASS / FAIL).

#include "lab_station_native.h"
#include "lab_station_util.h"

#include <godot_cpp/classes/animatable_body3d.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/area3d.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/cylinder_shape3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/physical_bone3d.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {
const double HIT_IMPULSE_PER_MS = 60.0; // N s on the chest per m/s of the cylinder's speed at the contact
const double HIT_LIFT = 30.0; // N s straight up, so a hit lifts the body a little
const double STUN_SECONDS = 3.0;
const double MAX_BODY_SPEED = 25.0; // m/s: faster is an explosion
const Vector3 CHECK_START(0.0, 0.3, -13.0); // where --stun-check puts the character: on the sweeper's platform, where the bar comes round to it
const double IMMUNE_SECONDS = 6.3; // --stun-check only: after getting up the cylinders cannot stun again for this long, so that it can walk and be judged
const double REHIT_SECONDS = 0.5; // one cylinder does not hit again sooner than this
const double BONE_REACH = 0.12; // m: a lying body is touched when a part's centre is this close to the cylinder's surface
const int64_t WALK_START_AFTER = 90; // frames after the recovery (the get-up blend is over)
const int64_t WALK_FRAMES = 72;
const double MIN_FOOT_TRAVEL = 0.12; // m the foot moves in the body's frame while walking (a walk stride is ~0.5 m)

Vector3 tenth(const Vector3 &p_value) {
	return p_value.snapped(Vector3(0.1, 0.1, 0.1));
}
} // namespace

void LabStunCourse::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_player", "value"), &LabStunCourse::set_player);
	ClassDB::bind_method(D_METHOD("get_player"), &LabStunCourse::get_player);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "player", PROPERTY_HINT_NODE_TYPE, "Node3D"), "set_player", "get_player");
	ClassDB::bind_method(D_METHOD("set_checking", "value"), &LabStunCourse::set_checking);
	ClassDB::bind_method(D_METHOD("get_checking"), &LabStunCourse::get_checking);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "checking"), "set_checking", "get_checking");
}

void LabStunCourse::_ready() {
	lab::static_box(this, Vector3(9.0, 0.2, 9.0), Vector3(0.0, 0.1, -2.0), Color(0.38, 0.42, 0.5)); // a platform with two sliding pillars
	lab::static_box(this, Vector3(9.0, 0.2, 9.0), Vector3(0.0, 0.1, -15.0), Color(0.42, 0.38, 0.5)); // a platform with the sweeper
	add_cylinder(true, Vector3(0.0, 1.1, 0.0), 3.4, 1.9, 0.0);
	add_cylinder(true, Vector3(0.0, 1.1, -4.0), 3.4, 2.3, 2.0);
	add_cylinder(false, Vector3(0.0, 0.9, -15.0), 0.0, 1.7, 0.0);
	for (int post = 0; post < 8; ++post) { // marker posts along the walkway, to see how fast things move
		lab::static_box(this, Vector3(0.12, 0.7, 0.12), Vector3(5.5, 0.35, 8.0 - post * 4.0), Color(0.8, 0.8, 0.8));
	}
	CanvasLayer *layer = memnew(CanvasLayer);
	label = lab::hud_label(Vector2(16.0, 96.0), Color(1.0, 0.95, 0.4));
	layer->add_child(label);
	add_child(layer);
}

// "slide": a vertical pillar moving along x; otherwise a horizontal bar turning round y.
void LabStunCourse::add_cylinder(bool p_slide, const Vector3 &p_origin, double p_amplitude, double p_speed, double p_phase) {
	AnimatableBody3D *body = memnew(AnimatableBody3D);
	body->set_sync_to_physics(true);
	const double radius = p_slide ? 0.3 : 0.14;
	const double height = p_slide ? 1.8 : 3.8;
	Ref<CylinderShape3D> cylinder;
	cylinder.instantiate();
	cylinder->set_radius(radius);
	cylinder->set_height(height);
	Ref<CylinderMesh> cylinder_mesh;
	cylinder_mesh.instantiate();
	cylinder_mesh->set_top_radius(radius);
	cylinder_mesh->set_bottom_radius(radius);
	cylinder_mesh->set_height(height);
	CollisionShape3D *shape = lab::shape_node(cylinder);
	MeshInstance3D *mesh = lab::mesh_node(cylinder_mesh, lab::paint(p_slide ? Color(0.95, 0.5, 0.1) : Color(0.85, 0.15, 0.15)));
	if (!p_slide) {
		shape->set_rotation_degrees(Vector3(0, 0, 90.0));
		mesh->set_rotation_degrees(Vector3(0, 0, 90.0));
	}
	body->add_child(shape);
	body->add_child(mesh);
	Area3D *area = memnew(Area3D); // a little bigger than the cylinder: the hit
	area->set_collision_mask(2); // the player lives on layer 2
	Ref<CylinderShape3D> area_cylinder;
	area_cylinder.instantiate();
	area_cylinder->set_radius(radius + 0.1);
	area_cylinder->set_height(height + 0.1);
	CollisionShape3D *area_shape = lab::shape_node(area_cylinder);
	area_shape->set_rotation(shape->get_rotation());
	area->add_child(area_shape);
	body->add_child(area);
	body->set_position(p_origin);
	add_child(body);
	cylinders.push_back({ body, p_slide, p_origin, p_amplitude, p_speed, p_phase, Vector3(), 0.0, area, radius, height, 0.0 });
}

void LabStunCourse::_physics_process(double p_delta) {
	++frame;
	time += p_delta;
	for (Cylinder &entry : cylinders) {
		const Vector3 before = entry.body->get_global_position();
		if (entry.slide) {
			const double offset = std::sin(time * entry.speed + entry.phase) * entry.amplitude;
			entry.body->set_position(entry.origin + Vector3(offset, 0.0, 0.0));
			// (analytic: a sync_to_physics body's global_position lags, so the difference of positions was 0 and no hit ever registered)
			entry.velocity = Vector3(std::cos(time * entry.speed + entry.phase) * entry.amplitude * entry.speed, 0.0, 0.0);
			continue;
		}
		Vector3 rotation = entry.body->get_rotation();
		rotation.y = time * entry.speed;
		entry.body->set_rotation(rotation);
		entry.omega = entry.speed;
		entry.velocity = (entry.body->get_global_position() - before) / (real_t)std::max(p_delta, 0.0001);
	}
	if (player == nullptr) {
		return;
	}
	if (!connected) {
		connected = true;
		player->connect("stunned", callable_mp(this, &LabStunCourse::on_stunned));
		player->connect("recovered_from_stun", callable_mp(this, &LabStunCourse::on_recovered));
	}
	if (checking && frame == 40) { // the check: the character stands still where the sweeper bar comes round and hits it
		const bool pillar = OS::get_singleton()->get_cmdline_user_args().has("--stun-pillar"); // (where a sliding pillar passes through)
		player->set_global_position(get_global_position() + (pillar ? Vector3(0.5, 0.3, 0.0) : CHECK_START));
		player->set("velocity", Vector3());
		player->set_rotation(Vector3());
		player->set("movement_input_override", Vector2());
	}
	for (size_t i = 0; i < cylinders.size(); ++i) {
		if (time >= cylinders[i].next_hit && touches(cylinders[i])) {
			on_touched(player, (int64_t)i);
		}
	}
	measure();
	update_label();
	if (checking) {
		judge();
	}
}

// Standing or getting up, the character is its capsule. Down, it is the ragdoll's parts (the capsule stays upright over a body that lies under the bar).
bool LabStunCourse::touches(const Cylinder &p_cylinder) const {
	if (!(bool)player->call("is_stunned")) {
		return p_cylinder.area->overlaps_body(player);
	}
	Object *ragdoll = player->get("_ragdoll");
	if (ragdoll == nullptr || !(bool)ragdoll->call("is_active")) {
		return false;
	}
	const Transform3D at = p_cylinder.body->get_global_transform();
	const Vector3 axis = at.basis.get_column(p_cylinder.slide ? 1 : 0).normalized() * (real_t)(p_cylinder.height * 0.5);
	const Vector3 from = at.origin - axis, along = axis * 2.0f;
	const Array bodies = ((Dictionary)ragdoll->get("bodies")).values();
	for (int i = 0; i < bodies.size(); ++i) {
		const Vector3 part = Object::cast_to<PhysicalBone3D>((Object *)bodies[i])->get_global_position();
		const real_t share = CLAMP((part - from).dot(along) / along.length_squared(), (real_t)0, (real_t)1);
		if (part.distance_to(from + along * share) < p_cylinder.radius + BONE_REACH) {
			return true;
		}
	}
	return false;
}

void LabStunCourse::on_touched(Node *p_body, int64_t p_index) {
	if (p_body != player || time < immune_until) {
		return;
	}
	Cylinder &entry = cylinders[p_index];
	entry.next_hit = time + REHIT_SECONDS;
	Vector3 velocity = entry.velocity;
	if (!OS::get_singleton()->get_environment("DBG_STUN").is_empty()) {
		UtilityFunctions::print(vformat("STUN_TOUCH kind=%s speed=%.2f", entry.slide ? "slide" : "sweep", velocity.length()));
	}
	if (!entry.slide) { // the bar's speed where it meets the character: omega x r
		const Vector3 arm = (player->get_global_position() + Vector3(0.0, 0.9, 0.0)) - entry.body->get_global_position();
		velocity = Vector3(0.0, entry.omega, 0.0).cross(arm);
	}
	if (velocity.length() < 0.2) {
		return;
	}
	player->call("stun", velocity * (real_t)HIT_IMPULSE_PER_MS + Vector3(0.0, HIT_LIFT, 0.0), STUN_SECONDS);
}

void LabStunCourse::on_stunned(const Vector3 &p_impulse) {
	++stuns;
	player->set("movement_input_override", checking ? Variant(Vector2()) : Variant());
	UtilityFunctions::print(vformat("STUN hit #%d at t=%.1f s", stuns, time));
}

void LabStunCourse::on_recovered() {
	++recoveries;
	recovered_frame = frame;
	immune_until = checking ? time + IMMUNE_SECONDS : 0.0;
	UtilityFunctions::print(vformat("STUN recovered #%d at t=%.1f s, the character stands at %s", recoveries, time, tenth(player->get_global_position())));
}

void LabStunCourse::measure() {
	if (!player->get_global_position().is_finite()) {
		nan = true;
		return;
	}
	Object *ragdoll = player->get("_ragdoll");
	if (ragdoll == nullptr || !(bool)ragdoll->call("is_active")) {
		return;
	}
	const Array bodies = ((Dictionary)ragdoll->get("bodies")).values();
	for (int i = 0; i < bodies.size(); ++i) {
		PhysicalBone3D *part = Object::cast_to<PhysicalBone3D>((Object *)bodies[i]);
		if (!part->get_global_position().is_finite()) {
			nan = true;
			return;
		}
		fastest = std::max(fastest, (double)part->get_linear_velocity().length());
	}
}

void LabStunCourse::update_label() {
	const String state = (bool)player->call("is_stunned")
			? vformat("STUNNED %.1f s", (double)player->get("_stun_left"))
			: (time < immune_until ? vformat("up again: safe for %.1f s", immune_until - time) : String("walk into the cylinders"));
	label->set_text(vformat("STUN COURSE (x = 62, z = 55)   hits %d   recoveries %d   %s", stuns, recoveries, state));
}

// After the get-up the character must walk and its legs must move (the bug: the pose froze mid-stride while the capsule kept moving): the immunity is waited
// out, the character walks forward 1.2 s and the animation must be on and the feet must travel in the skeleton's space.
void LabStunCourse::judge() {
	if (!verdict.is_empty()) {
		return;
	}
	PackedStringArray problems;
	const int64_t since = frame - recovered_frame;
	Object *body = player->get("body");
	if (recoveries >= 1 && since >= WALK_START_AFTER && since < WALK_START_AFTER + WALK_FRAMES) {
		player->set("movement_input_override", Vector2(0.0, 1.0)); // (away from the course's bar: +z, where the floor is clear)
		Skeleton3D *skeleton = Object::cast_to<Skeleton3D>((Object *)body->get("skeleton"));
		int foot = -1;
		for (int bone = 0; bone < skeleton->get_bone_count(); ++bone) { // the left foot, by its name on the stock rig (foot_l) or a Mixamo one
			const String name = skeleton->get_bone_name(bone);
			if (name == "foot_l" || name.ends_with("LeftFoot")) {
				foot = bone;
				break;
			}
		}
		if (foot >= 0 && since >= WALK_START_AFTER + 12) {
			const Vector3 at = skeleton->get_bone_global_pose(foot).origin;
			foot_min = feet_seen ? foot_min.min(at) : at;
			foot_max = feet_seen ? foot_max.max(at) : at;
			feet_seen = true;
		}
	} else if (recoveries >= 1 && since >= WALK_START_AFTER + WALK_FRAMES) {
		player->set("movement_input_override", Vector2());
		if (nan) {
			problems.append("NaN");
		}
		if (fastest > MAX_BODY_SPEED) {
			problems.append(vformat("explosion %.1f m/s", fastest));
		}
		const double y = player->get_global_position().y;
		if (y < -1.0 || y > 3.0) {
			problems.append(vformat("the character is at y=%.1f", y));
		}
		const double travel = feet_seen ? (double)(foot_max - foot_min).length() : 0.0;
		AnimationPlayer *anim = Object::cast_to<AnimationPlayer>((Object *)body->get("anim_player"));
		if (!anim->is_active() || !anim->is_playing()) {
			problems.append("the animation is off after the get-up");
		}
		if (travel < MIN_FOOT_TRAVEL) {
			problems.append(vformat("the feet did not move while walking after the get-up (travel %.2f m)", travel));
		}
		UtilityFunctions::print(vformat("STUN_WALK foot_travel=%.2f m anim=%s active=%s", travel, anim->get_current_animation(), anim->is_active()));
		finish(problems);
	} else if (frame > 2400) {
		problems.append(vformat("no stun and recovery (hits %d, recoveries %d)", stuns, recoveries));
		finish(problems);
	}
}

void LabStunCourse::finish(const PackedStringArray &p_problems) {
	verdict = p_problems.is_empty() ? "PASS" : "FAIL";
	UtilityFunctions::print(vformat("STUN_DETAIL hits=%d recoveries=%d fastest_body=%.1f m/s final_position=%s", stuns, recoveries, fastest, tenth(player->get_global_position())));
	UtilityFunctions::print(vformat("STUN_RESULT %s %s", verdict, String("; ").join(p_problems)));
	get_tree()->quit(p_problems.is_empty() ? 0 : 1);
}

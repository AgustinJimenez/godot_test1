// What the dummy stations share (LabDummyStation), and LabDummyDrops: four stations where a dummy character falls again and again to show the ragdoll (down a
// staircase, down a ramp, off a 3 m ledge, off a 5.5 m tower). Each dummy is a real Player (no input, camera and HUD off): it stands for a moment, is shoved
// (Player.stun), lies for a few seconds, gets up and is put back at its start. The lab puts it at x = 100, z = 70; it only acts while the character is near.
// Live: `-- --spawn=dummies`. Check: `... --headless --fixed-fps 60 --quit-after 3000 ... -- --dummy-check` (DUMMY_RESULT PASS / FAIL): every dummy got
// knocked down and got up at least once, no NaN, no body faster than MAX_BODY_SPEED, no dummy below the floor.

#include "human_avatar_native.h"
#include "lab_station_native.h"
#include "lab_station_util.h"
#include "player_body_native.h"

#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/physical_bone3d.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/scene_tree_timer.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;

namespace {
const double STUN_SECONDS = 4.5;
const double STAND_SECONDS = 1.4; // the dummy stands here before the shove
const double REST_SECONDS = 1.5; // ... and after it has stood up again, before it is put back: it waits on idle
const double MAX_BODY_SPEED = 30.0; // m/s: the 5.5 m tower makes about 10 m/s on landing; faster is an explosion
const int64_t CHECK_FRAMES = 2700;
const double STATION_SPACING = 7.0;
const int64_t SHOT_FRAMES[] = { 100, 120, 140, 170, 210, 260, 330 };
} // namespace

void LabDummyStation::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_active", "on"), &LabDummyStation::set_active);
	ClassDB::bind_method(D_METHOD("_watched_near", "margin"), &LabDummyStation::watched_near, DEFVAL(0.0));
	ClassDB::bind_method(D_METHOD("is_busy"), &LabDummyStation::is_busy);
	ClassDB::bind_method(D_METHOD("set_checking", "value"), &LabDummyStation::set_checking);
	ClassDB::bind_method(D_METHOD("get_checking"), &LabDummyStation::get_checking);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "checking"), "set_checking", "get_checking");
	ClassDB::bind_method(D_METHOD("set_staggered", "value"), &LabDummyStation::set_staggered);
	ClassDB::bind_method(D_METHOD("get_staggered"), &LabDummyStation::get_staggered);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "staggered"), "set_staggered", "get_staggered");
	ClassDB::bind_method(D_METHOD("set_watch", "value"), &LabDummyStation::set_watch);
	ClassDB::bind_method(D_METHOD("get_watch"), &LabDummyStation::get_watch);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "watch", PROPERTY_HINT_NODE_TYPE, "Node3D"), "set_watch", "get_watch");
	ClassDB::bind_method(D_METHOD("set_active_radius", "value"), &LabDummyStation::set_active_radius);
	ClassDB::bind_method(D_METHOD("get_active_radius"), &LabDummyStation::get_active_radius);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "active_radius"), "set_active_radius", "get_active_radius");
	ClassDB::bind_method(D_METHOD("set_character", "value"), &LabDummyStation::set_character);
	ClassDB::bind_method(D_METHOD("get_character"), &LabDummyStation::get_character);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "character"), "set_character", "get_character");
}

void LabDummyStation::_ready() {
	hud();
	build_next();
}

// One step per call. Staggered: a pause between dummies (each one takes a moment to build, so the hitches are spread out); otherwise everything at once.
void LabDummyStation::build_next() {
	while (build_step < build_steps()) {
		if (staggered && is_inside_tree()) {
			if (build_step >= 0) {
				const int step = build_step;
				build_step = -(step + 1); // waiting for the timer
				get_tree()->create_timer(0.35)->connect("timeout", callable_mp(this, &LabDummyStation::build_next));
				return;
			}
		}
		if (build_step < 0) {
			build_step = -build_step - 1;
		}
		build(build_step);
		++build_step;
	}
}

void LabDummyStation::add_hud(double p_y, const Color &p_color) {
	CanvasLayer *layer = memnew(CanvasLayer);
	label = lab::hud_label(Vector2(16.0, p_y), p_color);
	layer->add_child(label);
	add_child(layer);
}

// A Player of the saved `character`, added as a child, with no input, camera or HUD.
Node3D *LabDummyStation::make_dummy() {
	Node *profile = get_node_or_null(NodePath("/root/PlayerProfile"));
	const Variant profile_before = profile->get("human_character");
	PlayerBody::set_share_clips(true); // (the dummies of one character share their clips)
	HumanAvatar::set_build_without_head_hair(true); // (16 dummies with strand hair cost seconds per frame)
	profile->set("human_character", character); // (the body builds its avatar from the profile when it is ready, i.e. when it is added below)
	Ref<PackedScene> scene = ResourceLoader::get_singleton()->load("res://actors/player/player.tscn");
	Node3D *dummy = Object::cast_to<Node3D>(scene->instantiate());
	dummy->get_node<Node>("Body")->set("simulate_avatar_cloth", false); // (simulated cloths would cost more than the lab can spare)
	dummy->set("third_person_start", false); // (or its camera would take the view from the lab character)
	Camera3D *view = get_viewport()->get_camera_3d(); // (a dummy built later must not take the view from the lab character)
	add_child(dummy);
	profile->set("human_character", profile_before);
	HumanAvatar::set_build_without_head_hair(false);
	PlayerBody::set_share_clips(false);
	for (const char *name : { "camera", "debug_cam" }) {
		Camera3D *own = Object::cast_to<Camera3D>((Object *)dummy->get(name));
		own->set_current(false);
	}
	if (view != nullptr) {
		view->make_current();
	}
	Object *hud = dummy->get("hud");
	hud->set("visible", false);
	dummy->set("movement_input_override", Vector2());
	dummy->set_process_input(false);
	dummy->set_process_unhandled_input(false);
	return dummy;
}

bool LabDummyStation::watched_near(double p_margin) const {
	return watch == nullptr || watch->get_global_position().distance_to(get_global_position() + watch_point()) <= active_radius + p_margin;
}

void LabDummyStation::measure(Node3D *p_dummy) {
	const Vector3 position = p_dummy->get_global_position();
	if (!position.is_finite()) {
		nan = true;
		return;
	}
	lowest = std::min(lowest, (double)position.y);
	Object *ragdoll = p_dummy->get("_ragdoll");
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

// A camera of its own (for the recordings): the lab's follows the lab character.
void LabDummyStation::set_camera(const Vector3 &p_eye, const Vector3 &p_target) {
	if (view_camera == nullptr) {
		view_camera = memnew(Camera3D);
		view_camera->set_as_top_level(true);
		view_camera->set_fov(62.0);
		add_child(view_camera);
		view_camera->set_global_position(get_global_position() + p_eye);
		view_camera->look_at(get_global_position() + p_target);
	}
	view_camera->make_current();
}

void LabDummyStation::finish(const PackedStringArray &p_problems, const String &p_prefix) {
	verdict = p_problems.is_empty() ? "PASS" : "FAIL";
	UtilityFunctions::print(vformat("%s_RESULT %s %s", p_prefix, verdict, String("; ").join(p_problems)));
	get_tree()->quit(p_problems.is_empty() ? 0 : 1);
}

// Switched off while the character is far (the lab calls this): the dummies stop animating, running their foot IK and falling (they stay in place, drawn).
void LabDummyStation::set_active(bool p_on) {
	set_process_mode(p_on ? Node::PROCESS_MODE_INHERIT : Node::PROCESS_MODE_DISABLED);
	if (label != nullptr) {
		Object::cast_to<CanvasLayer>(label->get_parent())->set_visible(p_on);
	}
}

void LabDummyDrops::_bind_methods() {}

void LabDummyDrops::build(int p_step) {
	const Color stone(0.5, 0.52, 0.6);
	const double x = p_step * STATION_SPACING;
	if (p_step == 0) {
		const double top = 1.8;
		lab::static_box(this, Vector3(3.0, top, 2.6), Vector3(x, top * 0.5, -1.3), stone);
		for (int step = 0; step < 10; ++step) { // 10 steps 0.18 m high, 0.32 m deep
			const double height = std::max(top - 0.18 * (step + 1), 0.02);
			lab::static_box(this, Vector3(3.0, height, 0.32), Vector3(x, height * 0.5, 0.16 + 0.32 * step), step % 2 == 0 ? stone : Color(0.44, 0.46, 0.54));
		}
		add_station(p_step, Vector3(0.0, top + 0.05, -0.35), 330.0, "stairs");
	} else if (p_step == 1) {
		const double angle = Math::deg_to_rad(32.0);
		const double run = 7.0;
		const double top = run * Math::sin(angle);
		lab::static_box(this, Vector3(3.0, top, 2.6), Vector3(x, top * 0.5, -1.3), Color(0.55, 0.5, 0.6));
		lab::static_box(this, Vector3(3.0, 0.3, run), Vector3(x, top * 0.5 - 0.15 * Math::cos(angle), run * 0.5 * Math::cos(angle)), Color(0.6, 0.55, 0.65), Vector3(angle, 0.0, 0.0));
		add_station(p_step, Vector3(0.0, top + 0.05, -0.35), 420.0, "ramp");
	} else {
		const double height = p_step == 2 ? 3.0 : 5.5;
		lab::static_box(this, Vector3(3.0, height, 3.0), Vector3(x, height * 0.5, -1.5), height < 4.0 ? Color(0.5, 0.58, 0.55) : Color(0.58, 0.5, 0.5));
		add_station(p_step, Vector3(0.0, height + 0.05, -0.6), 240.0, vformat("ledge %.1f m", height));
	}
}

// Every station falls towards +z; the dummy starts on the high end facing +z (a Player faces -z at yaw 0, so yaw 180).
void LabDummyDrops::add_station(int p_index, const Vector3 &p_start, double p_push, const String &p_name) {
	const Vector3 origin(p_index * STATION_SPACING, 0.0, 0.0);
	Node3D *dummy = make_dummy();
	const int64_t index = (int64_t)stations.size();
	stations.push_back({ dummy, get_global_position() + origin + p_start, p_push, 0.0, 1.0e300, 0.0, p_name, "stand", 0, 0 });
	dummy->connect("stunned", callable_mp(this, &LabDummyDrops::on_stunned).bind(index));
	dummy->connect("recovered_from_stun", callable_mp(this, &LabDummyDrops::on_recovered).bind(index));
	dummy->connect("got_up", callable_mp(this, &LabDummyDrops::on_got_up).bind(index));
	reset(stations.back());
}

void LabDummyDrops::reset(Station &p_station) {
	p_station.dummy->set_global_position(p_station.start);
	p_station.dummy->set_rotation(Vector3(0.0, Math_PI, 0.0));
	p_station.dummy->set("velocity", Vector3());
	p_station.state = "stand";
	p_station.timer = STAND_SECONDS;
}

void LabDummyDrops::on_stunned(const Vector3 &p_impulse, int64_t p_index) {
	++stations[p_index].stuns;
}

void LabDummyDrops::on_recovered(int64_t p_index) {
	++stations[p_index].recoveries;
	stations[p_index].state = "getting_up";
	stations[p_index].timer = 99.0;
}

void LabDummyDrops::on_got_up(int64_t p_index) {
	stations[p_index].state = "rest";
	stations[p_index].timer = REST_SECONDS;
}

void LabDummyDrops::_physics_process(double p_delta) {
	if (OS::get_singleton()->get_cmdline_user_args().has("--dummy-cam")) { // a camera that looks at the four stations from the south
		set_camera(Vector3(10.5, 3.2, 17.0), Vector3(10.5, 1.8, 3.0));
	}
	++frame;
	PackedStringArray text;
	for (Station &entry : stations) {
		entry.timer -= p_delta;
		if (entry.state == "stand") {
			if (entry.timer <= 0.0 && watched_near()) {
				entry.dummy->call("stun", Vector3(0.0, 40.0, entry.push), STUN_SECONDS);
				entry.state = "down";
			}
		} else if (entry.state == "rest") {
			if (entry.timer <= 0.0) {
				reset(entry);
			}
		}
		measure(entry.dummy);
		const Vector3 position = entry.dummy->get_global_position();
		entry.lowest = std::min(entry.lowest, (double)position.y);
		entry.travel = std::max(entry.travel, (double)Vector2(position.x - entry.start.x, position.z - entry.start.z).length());
		text.append(vformat("%s %d/%d", entry.name, entry.recoveries, entry.stuns));
	}
	if (label != nullptr) {
		label->set_text("DUMMY DROPS (x = 100, z = 70)   falls (got up / knocked down): " + String("   ").join(text));
	}
	if (checking) {
		judge();
	}
}

bool LabDummyDrops::is_busy() const {
	for (const Station &entry : stations) {
		if ((bool)entry.dummy->call("is_stunned") || entry.state == "down") {
			return true;
		}
	}
	return false;
}

void LabDummyDrops::judge() {
	if (!verdict.is_empty() || frame < CHECK_FRAMES) {
		return;
	}
	PackedStringArray problems;
	for (const Station &entry : stations) {
		// (the dummy must really come down from its station, at least 70% of its start height; the ramp ends in a lip a dummy can rest on)
		if (entry.lowest > 0.3 * entry.start.y || entry.travel < 0.8) {
			problems.append(vformat("%s: the dummy did not fall from its station (lowest y %.2f, travelled %.2f m)", entry.name, entry.lowest, entry.travel));
		}
		if (entry.recoveries < 1) {
			problems.append(vformat("%s: knocked down %d, got up %d", entry.name, entry.stuns, entry.recoveries));
		}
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
	UtilityFunctions::print(vformat("DUMMY_DETAIL fastest_body=%.1f m/s lowest=%.2f", fastest, lowest));
	finish(problems, "DUMMY");
}

// `-- --dummy-shots --spawn=dummies`: saves PNGs of the lab view at some frames (run windowed with --fixed-fps 60).
void LabDummyDrops::_process(double p_delta) {
	if (!OS::get_singleton()->get_cmdline_user_args().has("--dummy-shots")) {
		return;
	}
	for (int64_t shot : SHOT_FRAMES) {
		if (shot == frame) {
			get_viewport()->get_texture()->get_image()->save_png(vformat("E:/Temp/claude/ikvideo/dummy_drops_%d.png", frame));
			if (shot == 330) {
				get_tree()->quit();
			}
		}
	}
}

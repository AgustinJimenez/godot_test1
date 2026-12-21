#include "foot_ik_recorder_native.h"

#include "foot_ik_modifier_native.h"

#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/collision_object3d.hpp>
#include <godot_cpp/variant/typed_array.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
const char *TRACE_PATH = "user://foot_ik_live.jsonl";
const int64_t WINDOW_FRAMES = 6000;
const double RAY_UP = 0.6; // m above the bone where the ground ray starts
const double RAY_DOWN = 1.2; // m below the bone where it ends

double snap(double p_value, double p_step = 0.001) {
	return Math::round(p_value / p_step) * p_step;
}

Array v3(const Vector3 &p_value) {
	Array a;
	a.push_back(snap(p_value.x));
	a.push_back(snap(p_value.y));
	a.push_back(snap(p_value.z));
	return a;
}
} // namespace

void FootIkRecorder::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_recording", "value"), &FootIkRecorder::set_recording);
	ClassDB::bind_method(D_METHOD("get_recording"), &FootIkRecorder::get_recording);
	ClassDB::bind_method(D_METHOD("mark"), &FootIkRecorder::mark);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "recording", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_recording", "get_recording");
}

void FootIkRecorder::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	set_process_priority(1000); // after the skeleton and the Foot IK modifiers did their work
	set_process_mode(Node::PROCESS_MODE_PAUSABLE);
	set_process(false);
	set_process_unhandled_key_input(true);
	add_to_group("foot_ik_recorder");
}

void FootIkRecorder::_unhandled_key_input(const Ref<InputEvent> &p_event) {
	Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || key->is_echo()) {
		return;
	}
	if (key->get_keycode() == KEY_F10) {
		set_recording(!recording);
	} else if (key->get_keycode() == KEY_F11 && recording) {
		mark();
	}
}

void FootIkRecorder::set_recording(bool p_value) {
	if (p_value == recording) {
		return;
	}
	recording = p_value;
	if (is_inside_tree()) {
		set_process(p_value);
	}
	if (p_value) {
		start();
	} else {
		stop();
	}
}

// Flags the current moment ("it looks wrong now"); look for "mark" lines in the file.
void FootIkRecorder::mark() {
	marks++;
	Node3D *player = Object::cast_to<Node3D>(get_parent());
	Dictionary d;
	d["kind"] = "mark";
	d["mark"] = marks;
	d["frame"] = (int64_t)Engine::get_singleton()->get_process_frames();
	d["run_id"] = run_id;
	d["root"] = player ? v3(player->get_global_position()) : Array();
	write(d);
	say(String("Foot IK mark ") + String::num_int64(marks));
}

void FootIkRecorder::start() {
	run_id = Time::get_singleton()->get_datetime_string_from_system(false, true).replace(" ", "T") + "_" + String::num_int64(Time::get_singleton()->get_ticks_msec());
	Ref<Resource> script = ResourceLoader::get_singleton()->load("res://tests/manual/foot_ik/foot_ik_trace_writer.gd");
	writer = script.is_valid() ? script->call("new", String(TRACE_PATH), WINDOW_FRAMES) : Variant();
	frames = 0;
	marks = 0;
	say("Foot IK recording ON (F10 stop, F11 mark)");
}

void FootIkRecorder::stop() {
	const String where = ProjectSettings::get_singleton()->globalize_path(TRACE_PATH);
	say(String("Foot IK recording OFF: ") + String::num_int64(frames) + " frames, " + String::num_int64(marks) + " marks -> " + where);
	writer = Variant();
}

void FootIkRecorder::_process(double) {
	Node3D *player = Object::cast_to<Node3D>(get_parent());
	if (player == nullptr) {
		return;
	}
	Object *body = player->get("body");
	if (body == nullptr || ((Object *)body->get("skeleton")) == nullptr) {
		return;
	}
	Ref<World3D> world = player->get_world_3d();
	PhysicsDirectSpaceState3D *space = world.is_valid() ? world->get_direct_space_state() : nullptr;
	if (space == nullptr) {
		return;
	}
	const Vector3 velocity = player->get("velocity");
	CharacterBody3D *character = Object::cast_to<CharacterBody3D>(player);
	AnimationPlayer *anim = Object::cast_to<AnimationPlayer>((Object *)body->get("anim_player"));

	Dictionary frame;
	frame["kind"] = "foot_ik_live";
	frame["run_id"] = run_id;
	frame["frame"] = (int64_t)Engine::get_singleton()->get_process_frames();
	frame["time"] = snap(Time::get_singleton()->get_ticks_msec() / 1000.0);
	frame["root"] = v3(player->get_global_position());
	frame["velocity"] = v3(velocity);
	frame["speed"] = snap(Vector2(velocity.x, velocity.z).length());
	frame["on_floor"] = character ? character->is_on_floor() : false;
	frame["floor_angle_deg"] = character ? snap(Math::rad_to_deg((double)character->get_floor_angle()), 0.1) : 0.0;
	frame["animation"] = anim ? String(anim->get_current_animation()) : String();
	frame["ik"] = ik_state(body);
	Dictionary feet;
	const Vector3 facing = -player->get_global_basis().get_column(2);
	const char *sides[2] = { "left", "right" };
	const char *roles[2][2] = { { "LeftFoot", "LeftToeBase" }, { "RightFoot", "RightToeBase" } };
	for (int i = 0; i < 2; i++) {
		Vector3 foot_position;
		Vector3 toe_position;
		if (!bone_world(body, roles[i][0], foot_position) || !bone_world(body, roles[i][1], toe_position)) {
			continue;
		}
		feet[sides[i]] = foot(space, foot_position, toe_position, facing);
	}
	frame["feet"] = feet;
	frames++;
	write(frame);
}

Dictionary FootIkRecorder::foot(PhysicsDirectSpaceState3D *p_space, const Vector3 &p_ankle, const Vector3 &p_toe, const Vector3 &p_facing) {
	Dictionary under_ankle = ground(p_space, p_ankle);
	Dictionary under_toe = ground(p_space, p_toe);
	const bool ankle_hit = under_ankle["hit"];
	const bool toe_hit = under_toe["hit"];
	Dictionary out;
	out["ankle"] = v3(p_ankle);
	out["toe"] = v3(p_toe);
	out["ankle_above_ground"] = ankle_hit ? Variant(snap(p_ankle.y - (double)under_ankle["y"])) : Variant();
	out["toe_above_ground"] = toe_hit ? Variant(snap(p_toe.y - (double)under_toe["y"])) : Variant();
	out["ground_normal"] = under_ankle["normal"];
	out["ground_collider"] = under_ankle["collider"];
	out["toe_ground_collider"] = under_toe["collider"];
	if (ankle_hit && toe_hit) {
		// the ground's own rise under the foot, against how the foot itself points
		const Vector3 along = p_toe - p_ankle;
		const double run = Vector2(along.x, along.z).length();
		if (run > 0.01) {
			out["foot_pitch_deg"] = snap(Math::rad_to_deg(Math::atan2((double)along.y, run)), 0.1);
			const double rise = (double)under_toe["y"] - (double)under_ankle["y"];
			out["ground_pitch_deg"] = snap(Math::rad_to_deg(Math::atan2(rise, run)), 0.1);
		}
	}
	Node3D *player = Object::cast_to<Node3D>(get_parent());
	out["ankle_forward"] = snap((p_ankle - player->get_global_position()).dot(p_facing));
	return out;
}

Dictionary FootIkRecorder::ground(PhysicsDirectSpaceState3D *p_space, const Vector3 &p_at) {
	Node3D *player = Object::cast_to<Node3D>(get_parent());
	TypedArray<RID> exclude;
	CollisionObject3D *collider_body = Object::cast_to<CollisionObject3D>(player);
	if (collider_body) {
		exclude.push_back(collider_body->get_rid());
	}
	Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(p_at + Vector3(0, 1, 0) * RAY_UP, p_at - Vector3(0, 1, 0) * RAY_DOWN,
			(int64_t)player->get("collision_mask"), exclude);
	Dictionary hit = p_space->intersect_ray(query);
	Dictionary result;
	if (hit.is_empty()) {
		result["hit"] = false;
		result["y"] = 0.0;
		result["normal"] = Variant();
		result["collider"] = "";
		return result;
	}
	Node *collider = Object::cast_to<Node>((Object *)hit["collider"]);
	result["hit"] = true;
	result["y"] = (double)((Vector3)hit["position"]).y;
	result["normal"] = v3(hit["normal"]);
	result["collider"] = collider ? String(collider->get_class()) + "/" + String(collider->get_name()) : String();
	return result;
}

bool FootIkRecorder::bone_world(Object *p_body, const String &p_role, Vector3 &r_position) {
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>((Object *)p_body->get("skeleton"));
	const StringName name = p_body->call("resolve_bone_name", StringName(p_role));
	const int index = skeleton->find_bone(name);
	if (index < 0) {
		return false;
	}
	const Transform3D body_transform = p_body->get("global_transform");
	const Transform3D pose = p_body->call("get_visual_bone_global_pose", index);
	r_position = (body_transform * pose).origin;
	return true;
}

Dictionary FootIkRecorder::ik_state(Object *p_body) {
	bool v2_on = false;
	bool v2_present = false;
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>((Object *)p_body->get("skeleton"));
	for (int i = 0; i < skeleton->get_child_count(); i++) {
		if (FootIKV2Modifier *modifier = Object::cast_to<FootIKV2Modifier>(skeleton->get_child(i))) {
			v2_present = true;
			v2_on = modifier->get("enabled");
		}
	}
	Dictionary d;
	d["v2_present"] = v2_present;
	d["v2_enabled"] = v2_on;
	return d;
}

void FootIkRecorder::write(const Dictionary &p_frame) {
	if (writer.get_type() == Variant::OBJECT) {
		if (Object *w = writer) {
			w->call("capture", JSON::stringify(p_frame));
		}
	}
}

void FootIkRecorder::say(const String &p_message) {
	UtilityFunctions::print("[FootIkRecorder] ", p_message);
	Node3D *player = Object::cast_to<Node3D>(get_parent());
	if (player == nullptr) {
		return;
	}
	Object *hud = player->get("hud");
	if (hud != nullptr && hud->has_method("toast")) {
		hud->call("toast", p_message);
	}
}

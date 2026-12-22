// PlanetIKSoak: the script of moves and the audit of the foot IK.
#include "planet_ik_soak_native.h"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {

const double SNAP = 0.22; // m: an ankle moving more than this in one physics frame (beyond the body's own motion)
const double IK_POP = 0.06; // m: the distance between the IK pose and the animated one changing this much in one frame
const double PELVIS_POP = 0.06; // m the pelvis drop may change in one frame
const double SINK = 0.04; // m an ankle's lowest point may be under the ground
const double FLOAT_OVER = 0.15; // m an ankle may hang over the ground when the foot is meant to be planted
const int64_t MAX_EVENTS = 60; // events printed (the counts go on)

// What the player does, in turn: name, seconds, keys held, turn rate (degrees a second)
struct Move {
	const char *name;
	double seconds;
	const char *keys[2];
	double turn;
};
const Move SCRIPT[] = { { "walk", 6.0, { "move_forward", nullptr }, 0.0 }, { "idle", 2.0, { nullptr, nullptr }, 0.0 }, { "walk_turn_left", 5.0, { "move_forward", nullptr }, 35.0 },
	{ "jog", 6.0, { "move_forward", "sprint" }, 0.0 }, { "walk_turn_right", 5.0, { "move_forward", nullptr }, -35.0 }, { "idle", 2.0, { nullptr, nullptr }, 0.0 },
	{ "strafe_left", 4.0, { "move_left", nullptr }, 0.0 }, { "strafe_right", 4.0, { "move_right", nullptr }, 0.0 }, { "back", 4.0, { "move_back", nullptr }, 0.0 },
	{ "crouch_walk", 5.0, { "move_forward", "crouch" }, 0.0 }, { "idle_crouch", 2.0, { "crouch", nullptr }, 0.0 }, { "sprint_turn", 5.0, { "move_forward", "sprint" }, 50.0 },
	{ "stop_go", 6.0, { "move_forward", nullptr }, 0.0 }, { "spin_in_place", 3.0, { nullptr, nullptr }, 120.0 } };
const int64_t MOVES = sizeof(SCRIPT) / sizeof(SCRIPT[0]);

String rounded(double p_value, const char *p_format) {
	return vformat(p_format, p_value);
}

} // namespace

void PlanetIKSoak::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_sample"), &PlanetIKSoak::sample);
}

bool PlanetIKSoak::start(Player *p_player, PlanetWorld *p_planet, const String &p_log_path) {
	player = p_player;
	planet = p_planet;
	Object *body = player->get("body");
	skeleton = Object::cast_to<Skeleton3D>((Object *)body->get("skeleton"));
	modifier = skeleton->get_node_or_null(NodePath("FootIKV2"));
	if (modifier == nullptr) {
		UtilityFunctions::print("IK_SOAK FAIL the player has no FootIKV2 modifier");
		return false;
	}
	for (const char *side : { "left", "right" }) {
		const int64_t bone = skeleton->find_bone(String(side) == "left" ? "foot_l" : "foot_r"); // (the player's skeleton names them foot_l and foot_r)
		if (bone < 0) {
			PackedStringArray names;
			for (int index = 0; index < skeleton->get_bone_count(); index++) {
				names.push_back(skeleton->get_bone_name(index));
			}
			UtilityFunctions::print("IK_SOAK FAIL no ", side, " foot bone among ", names);
			return false;
		}
		bones[String(side)] = bone;
	}
	if (!p_log_path.is_empty()) {
		log = FileAccess::open(p_log_path, FileAccess::WRITE);
	}
	skeleton->connect("skeleton_updated", Callable(this, "_sample"));
	UtilityFunctions::print(vformat("IK_SOAK start seconds=%.0f modifier=%s weight=%.2f enabled=%s", seconds, modifier->get("name"), modifier->get("weight"), modifier->get("enabled")));
	return true;
}

// Called every physics frame by the lab: drives the player through the script.
void PlanetIKSoak::drive(int64_t p_frame) {
	frame = p_frame;
	Input *input = Input::get_singleton();
	if (step >= MOVES) {
		step = 0;
	}
	if (frame >= phase_end) {
		for (int i = 0; i < held.size(); i++) {
			input->action_release(held[i]);
		}
		held.clear();
		const Move *move = &SCRIPT[step];
		step++;
		while (!only.is_empty() && String(move->name) != only) {
			if (step >= MOVES) {
				step = 0;
			}
			move = &SCRIPT[step];
			step++;
		}
		phase = move->name;
		phase_end = frame + (int64_t)(move->seconds * 60.0);
		turn = move->turn;
		for (const char *key : move->keys) {
			if (key != nullptr) {
				input->action_press(key);
				held.push_back(key);
			}
		}
	}
	if (turn != 0.0) {
		player->rotate_y((real_t)(Math::deg_to_rad(turn) / 60.0));
	}
}

bool PlanetIKSoak::finished() const {
	return frame >= 60 + (int64_t)(seconds * 60.0);
}

// After the skeleton and its modifiers have done their work: look at the pose.
void PlanetIKSoak::sample() {
	const int64_t physics_frame = Engine::get_singleton()->get_physics_frames();
	if (physics_frame == last_sampled || frame < 120) {
		return;
	}
	last_sampled = physics_frame;
	Dictionary now;
	const Transform3D root = skeleton->get_global_transform();
	const Array sides = bones.keys();
	for (int64_t i = 0; i < sides.size(); i++) {
		now[sides[i]] = (root * skeleton->get_bone_global_pose((int64_t)bones[sides[i]])).origin;
	}
	const double pelvis = modifier->get("debug_pelvis_drop");
	const Dictionary animated = modifier->get("debug_animated_ankle");
	for (int64_t i = 0; i < sides.size(); i++) {
		const String side = sides[i];
		if (animated.has(StringName(side))) {
			now[side + String("_anim")] = animated[StringName(side)];
		}
	}
	now["pelvis"] = pelvis;
	now["body"] = player->get_global_position();
	frames_in[phase] = (int64_t)frames_in.get(phase, 0) + 1;
	if (!previous.is_empty()) {
		const Vector3 body_step = (Vector3)now["body"] - (Vector3)previous["body"];
		for (int64_t i = 0; i < sides.size(); i++) {
			const String side = sides[i];
			const double jump = ((Vector3)now[side] - (Vector3)previous[side] - body_step).length();
			note("SNAP", jump, jump > SNAP, side);
		}
		for (int64_t i = 0; i < sides.size(); i++) {
			const String side = sides[i];
			const String anim = side + String("_anim");
			if (now.has(anim) && previous.has(anim)) {
				// what the animation alone did this frame against what the IK made of it: a pop is the IK's own, a snap in both is the clip's
				const double animation_jump = ((Vector3)now[anim] - (Vector3)previous[anim] - body_step).length();
				const double shift_now = ((Vector3)now[side] - (Vector3)now[anim]).length();
				const double shift_before = ((Vector3)previous[side] - (Vector3)previous[anim]).length();
				note("IK_POP", std::abs(shift_now - shift_before), std::abs(shift_now - shift_before) > IK_POP, side);
				note("IK_SHIFT", shift_now, false, side);
				note("CLIP_SNAP", animation_jump, animation_jump > SNAP, side);
			}
		}
		const double pop = std::abs((double)now["pelvis"] - (double)previous["pelvis"]);
		note("PELVIS_POP", pop, pop > PELVIS_POP, "");
	}
	const bool standing = player->get_velocity().length() < 0.2f && player->is_on_floor();
	for (int64_t i = 0; i < sides.size(); i++) {
		const String side = sides[i];
		const double gap = ground_gap(now[side]);
		if (std::isnan(gap)) {
			continue;
		}
		note("SINK", -gap, gap < -SINK, side);
		// (an ankle sits about ankle_height over the ground when planted)
		const double over = gap - (double)modifier->get("ankle_height");
		if (standing) {
			note("FLOAT", over, over > FLOAT_OVER, side);
		}
	}
	if (log.is_valid()) {
		Dictionary line;
		line["f"] = physics_frame;
		line["phase"] = phase;
		line["speed"] = Math::snapped((double)player->get_velocity().length(), 0.01);
		line["pelvis"] = Math::snapped(pelvis, 0.0001);
		line["l"] = ((Vector3)now["left"]).snapped(Vector3(1, 1, 1) * 0.001f);
		line["r"] = ((Vector3)now["right"]).snapped(Vector3(1, 1, 1) * 0.001f);
		log->store_line(JSON::stringify(line));
	}
	const Dictionary plant = modifier->get("debug_plant_weight");
	const Dictionary state = modifier->get("debug_state");
	const Dictionary skip = modifier->get("debug_skip_reason");
	String detail;
	for (int64_t i = 0; i < sides.size(); i++) {
		const String side = sides[i];
		const String anim = side + String("_anim");
		double shift_here = 0.0;
		if (now.has(anim)) {
			shift_here = ((Vector3)now[side] - (Vector3)now[anim]).length();
		}
		detail += vformat(" %s[anim=%s shift=%.3f plant=%.2f %s %s]", side.left(1).to_upper(), now.has(anim) ? local(now[anim]) : String("-"), shift_here, (double)plant.get(StringName(side), -1.0),
				UtilityFunctions::str(state.get(StringName(side), "")), UtilityFunctions::str(skip.get(StringName(side), "")));
	}
	const Dictionary left_check = ((Dictionary)modifier->get("debug_reach_check")).get(StringName("left"), Dictionary());
	const Dictionary left_solve = ((Dictionary)modifier->get("debug_solve")).get(StringName("left"), Dictionary());
	detail += vformat(" Lreach=%.3f/%.3f res=%.3f clamped=%s", (double)left_check.get("hip_to_target", 0.0), (double)left_check.get("reach", 0.0), (double)left_solve.get("residual", 0.0),
			left_solve.get("clamped", false));
	recent.push_back(vformat("f%d %s v=%.2f L=%s R=%s pelvis=%.3f%s", physics_frame, phase, player->get_velocity().length(), local(now["left"]), local(now["right"]), pelvis, detail));
	if (after_left > 0) {
		UtilityFunctions::print("  after: ", recent[recent.size() - 1]);
		after_left--;
	}
	if (recent.size() > 9) {
		recent.remove_at(0);
	}
	previous = now;
}

// How far an ankle is over the ground the player walks on (ray down from above it), NAN with no ground.
double PlanetIKSoak::ground_gap(const Vector3 &p_point) const {
	const Ref<PhysicsRayQueryParameters3D> query = PhysicsRayQueryParameters3D::create(p_point + Vector3(0, 1, 0) * 0.8f, p_point - Vector3(0, 1, 0) * 2.0f, 1);
	const Dictionary hit = player->get_world_3d()->get_direct_space_state()->intersect_ray(query);
	if (hit.is_empty()) {
		return NAN;
	}
	return p_point.y - ((Vector3)hit["position"]).y;
}

// An ankle in the player's own axes (right, up, back), metres, rounded.
String PlanetIKSoak::local(const Vector3 &p_world) const {
	const Vector3 at = player->get_global_transform().affine_inverse().xform(p_world);
	return vformat("(%.2f %.2f %.2f)", at.x, at.y, at.z);
}

void PlanetIKSoak::note(const String &p_kind, double p_value, bool p_bad, const String &p_side) {
	const String key = vformat("%s/%s", p_kind, phase);
	const double size = p_kind == "SINK" || p_kind == "FLOAT" ? p_value : std::abs(p_value); // (how far under / over: the sign matters)
	if (size > (double)worst.get(key, -1.0e9)) {
		worst[key] = size;
	}
	if (!p_bad) {
		return;
	}
	counts[key] = (int64_t)counts.get(key, 0) + 1;
	events++;
	if (events <= MAX_EVENTS) {
		const double slope = player->is_on_floor() ? Math::rad_to_deg((double)player->get_floor_normal().angle_to(Vector3(0, 1, 0))) : -1.0;
		UtilityFunctions::print(vformat("IK_SOAK_EVENT %s frame=%d phase=%s %s value=%.3f speed=%.2f pelvis=%.3f slope=%.0f", p_kind, last_sampled, phase, p_side, p_value,
				player->get_velocity().length(), modifier->get("debug_pelvis_drop"), slope));
		if (events <= 12 && !recent.is_empty()) {
			UtilityFunctions::print("  before: ", String(" | ").join(recent));
			after_left = 2;
		}
		if (events <= 3 || (events <= 40 && (p_kind == "SNAP" || p_kind == "IK_POP"))) {
			UtilityFunctions::print("  animated=", modifier->get("debug_animated_ankle"), " target=", modifier->get("debug_target"), " state=", modifier->get("debug_state"), " stepping=",
					modifier->get("debug_stepping"), " skip=", modifier->get("debug_skip_reason"), " plant=", modifier->get("debug_plant_weight"), " solve=", modifier->get("debug_solve"), " ground=",
					modifier->get("debug_ground"));
		}
	}
}

void PlanetIKSoak::summary() {
	int64_t bad = 0;
	const Array keys = counts.keys();
	for (int64_t i = 0; i < keys.size(); i++) {
		bad += (int64_t)counts[keys[i]];
	}
	UtilityFunctions::print("IK_SOAK_COUNTS ", JSON::stringify(counts));
	Dictionary shown;
	const Array worst_keys = worst.keys();
	for (int64_t i = 0; i < worst_keys.size(); i++) {
		shown[worst_keys[i]] = Math::snapped((double)worst[worst_keys[i]], 0.001);
	}
	UtilityFunctions::print("IK_SOAK_WORST ", JSON::stringify(shown));
	UtilityFunctions::print("IK_SOAK_FRAMES ", JSON::stringify(frames_in));
	UtilityFunctions::print(vformat("IK_SOAK %s events=%d seconds=%.0f travelled=%.0f m", bad == 0 ? "PASS" : "ISSUES", bad, seconds, planet->planet_position().distance_to(start_position)));
	if (log.is_valid()) {
		log->close();
		log.unref();
	}
}

void PlanetIKSoak::mark_start() {
	start_position = planet->planet_position();
}

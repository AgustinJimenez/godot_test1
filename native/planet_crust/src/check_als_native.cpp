// The check of the ALS locomotion prototype (see lab_als_native.h). Every line of it caught, or would have caught, a real bug while the prototype was made: AGENT_TASKS/016.

#include "lab_als_native.h"

#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;
using namespace als;

namespace {
constexpr double STEP = 1.0 / 60.0;

bool near_to(double p_a, double p_b, double p_give = 0.01) {
	return Math::abs(p_a - p_b) < p_give;
}

String number(double p_value, const char *p_unit = "") {
	return vformat("%.3f", p_value) + p_unit;
}

String answer(bool p_got, bool p_wanted) {
	return vformat("got=%s expect=%s", p_got, p_wanted);
}
} // namespace

// --- helpers ---

void AlsLocomotionCheck::report(const String &p_label, bool p_ok, const String &p_detail) {
	if (!p_ok) {
		section_failures++;
		failures.push_back(p_label);
	}
	UtilityFunctions::print(vformat("  %s  %-56s %s", p_ok ? "PASS" : "FAIL", p_label, p_detail));
}

LabTask AlsLocomotionCheck::open(String p_title) {
	UtilityFunctions::print(vformat("--- %s ---", p_title));
	section_failures = 0;
	lab = lab_scene<AlsLocomotionPrototype>("res://tests/manual/als_locomotion_prototype/als_locomotion_prototype.tscn");
	add_child(lab);
	co_await lab_process_frames(this, 15);
	lab->body->set_global_position(Vector3(0.0, 0.0, 8.0));
	co_await lab_physics_frames(this, 20);
}

LabTask AlsLocomotionCheck::close() {
	if (section_failures > 0) {
		UtilityFunctions::print(vformat("  ^ %d failure(s) in this section", section_failures));
	}
	lab->queue_free();
	lab = nullptr;
	co_await lab_process_frame(this);
}

LabTask AlsLocomotionCheck::drive(double p_speed, int p_frames) {
	for (int i = 0; i < p_frames; i++) {
		lab->body->set_velocity(Vector3(0.0, lab->body->get_velocity().y, -p_speed));
		co_await lab_physics_frame(this);
	}
}

double AlsLocomotionCheck::head_height() const { // over the feet
	const int head = lab->facing->bone(lab->skeleton, "Head");
	return lab->skeleton->get_global_transform().xform(lab->skeleton->get_bone_global_pose(head).origin).y - lab->body->get_global_position().y;
}

// --- turning ---

// Degrees turned of the 90 asked for in half a second, with the camera turning at p_aim_rate.
double AlsLocomotionCheck::converge(double p_aim_rate) {
	lab->rotation_target_yaw = 0.0;
	lab->set_yaw(0.0);
	for (int i = 0; i < 30; i++) {
		lab->aim_yaw_rate = p_aim_rate;
		lab->smooth_character_rotation(Math_PI * 0.5, 500.0, STEP);
	}
	return Math::rad_to_deg(lab->yaw());
}

LabTask AlsLocomotionCheck::check_rotation() {
	co_await open("rotation rate + turn-in-place");
	const double slow = converge(0.0), fast = converge(300.0);
	report("aim rate 300 converges faster than 0", fast > slow + 1.0, vformat("slow=%.2f deg  fast=%.2f deg", slow, fast));
	report("neither overshoots the 90 deg target", slow <= 90.01 && fast <= 90.01, vformat("slow=%.2f fast=%.2f", slow, fast));

	const auto reset = [this](double p_camera_degrees) {
		lab->turning = false;
		lab->set_yaw(0.0);
		lab->rotation_target_yaw = 0.0;
		lab->pivot->set_rotation(Vector3(0.0, Math::deg_to_rad(p_camera_degrees), 0.0));
	};
	lab->rotation_mode = AlsLocomotionPrototype::LOOKING_DIRECTION;
	lab->body->set_global_position(Vector3(0.0, 0.0, 8.0));
	reset(0.0);
	co_await lab_physics_frames(this, 30);
	report("settled on floor before turn test", lab->body->is_on_floor(), vformat("is_on_floor=%s", lab->body->is_on_floor()));
	lab->pivot->set_rotation(Vector3(0.0, Math_PI * 0.5, 0.0)); // (ALS waits 0.75 * 45 / 135 = 0.25 s at 90 degrees)
	int fired = -1;
	for (int i = 0; i < 60 && fired < 0; i++) {
		co_await lab_physics_frame(this);
		fired = lab->turning ? i : -1;
	}
	report("idle turn-in-place fires on a held 90 deg", fired >= 0, vformat("fired after %d physics frames (~%.2fs)", fired, fired / 60.0));
	reset(20.0); // under the 45 it takes
	bool small = false;
	for (int i = 0; i < 60 && !small; i++) {
		co_await lab_physics_frame(this);
		small = lab->turning;
	}
	report("20 deg (under 45 threshold) never fires", !small, vformat("fired=%s", small));
	co_await close();
}

// --- the mantle: the scene has a ledge of 1 m at x = 0 and one of 1.8 m at x = 4, both with their wall at z = 3 ---

LabTask AlsLocomotionCheck::stand_at_ledge(double p_x, double p_z) {
	lab->mantling = false;
	lab->body->set_global_position(Vector3(p_x, 0.0, p_z));
	lab->body->set_velocity(Vector3());
	lab->set_yaw(Math_PI);
	co_await lab_physics_frame(this);
}

LabValue<bool> AlsLocomotionCheck::mantles(double p_x, double p_z, bool p_grounded) {
	co_await stand_at_ledge(p_x, p_z);
	co_return lab->try_start_mantle(p_grounded);
}

LabValue<AlsLocomotionCheck::MantleRun> AlsLocomotionCheck::full_mantle(double p_x) {
	co_await mantles(p_x, 2.6, true);
	MantleRun run;
	run.target = lab->mantle_to;
	bool seen = false;
	while (lab->mantling) {
		co_await lab_physics_frame(this);
		if (!seen && lab->mantle_time >= lab->mantle_length * 0.3) {
			run.middle = lab->body->get_global_position();
			seen = true;
		}
	}
	run.end = lab->body->get_global_position();
	co_return run;
}

LabTask AlsLocomotionCheck::check_mantle() {
	co_await open("mantle (real ALSMantleComponent trace settings)");
	const struct {
		const char *label;
		double x, z;
		bool grounded, expected;
	} cases[] = { { "low ledge (1.0m), grounded profile", 0.0, 2.6, true, true }, { "high ledge (1.8m), grounded profile", 4.0, 2.6, true, true }, { "low ledge (1.0m), falling profile", 0.0, 2.6, false, true },
		{ "high ledge (1.8m) REJECTED mid-jump", 4.0, 2.6, false, false }, { "out of reach at 0.85m, grounded", 0.0, 2.15, true, false } };
	for (const auto &one : cases) {
		const bool got = co_await mantles(one.x, one.z, one.grounded);
		report(one.label, got == one.expected, answer(got, one.expected));
	}
	// A slot narrower than the body at the place it would stand. (The way down that finds the ledge is the same column as the check for room, in ALS too: a low ceiling there is found as a ledge, so that is no case
	// of its own; the crouch section has one.)
	StaticBody3D *slot[] = { add_box_body(Vector3(1.0, 2.0, 0.6), Vector3(-0.75, 2.0, 3.15)), add_box_body(Vector3(1.0, 2.0, 0.6), Vector3(0.75, 2.0, 3.15)) };
	co_await lab_physics_frames(this, 12);
	const bool in_slot = co_await mantles(0.0, 2.6, true);
	report("0.5m slot rejects mantle (start-penetration)", !in_slot, answer(in_slot, false));
	slot[0]->queue_free();
	slot[1]->queue_free();
	co_await lab_physics_frames(this, 12);
	const bool again = co_await mantles(0.0, 2.6, true);
	report("...and mantles again once removed", again, answer(again, true));

	const Ref<Curve> low = lab->mantle_low.position, high = lab->mantle_high.position;
	report("low position curve: ~0 before its 0.3 ramp start", low->sample(0.2) < 0.01, number(low->sample(0.2)));
	report("low position curve: 1.0 at t=0.7 (end of real ramp)", near_to(low->sample(0.7), 1.0), number(low->sample(0.7)));
	report("high curve domain extends to 2.1 (real, longer than low's [0,1])", near_to(high->get_max_domain(), 2.1, 0.001), number(high->get_max_domain()));

	const MantleRun on_low = co_await full_mantle(0.0), on_high = co_await full_mantle(4.0);
	report("low mantle lands EXACTLY on target", on_low.end.distance_to(on_low.target) < 0.01, vformat("final=%s target=%s", on_low.end, on_low.target));
	report("high mantle lands EXACTLY on target too", on_high.end.distance_to(on_high.target) < 0.01, vformat("final=%s target=%s", on_high.end, on_high.target));
	const Vector3 straight = Vector3(0.0, 0.0, 2.6).lerp(on_low.target, 0.3);
	report("mid-climb position diverges from a naive straight lerp", on_low.middle.distance_to(straight) > 0.05, vformat("curve-driven=%s naive-lerp=%s dist=%.3f", on_low.middle, straight, on_low.middle.distance_to(straight)));

	co_await mantles(0.0, 2.6, true); // (1 m is as high as this clip goes)
	report("low mantle PlayRate is the real constant 1.0", near_to(lab->mantle_rate, 1.0, 1e-5), number(lab->mantle_rate));
	report("low mantle at its OWN HighHeight starts at 0 (full curve)", near_to(lab->mantle_start, 0.0, 1e-5), vformat("%.4f", lab->mantle_start));
	co_await lab_physics_frames(this, 30);
	co_await mantles(4.0, 2.6, true);
	report("high mantle PlayRate is the real constant 1.2", near_to(lab->mantle_rate, 1.2, 1e-5), number(lab->mantle_rate));
	report("high mantle at a mid-range height skips partway into the curve", lab->mantle_start > 0.01 && lab->mantle_start < 0.6, vformat("%.4f (expect between 0 and 0.6)", lab->mantle_start));
	co_await close();
}

// Not how far the hands are from the ledge: that is the shoulder's distance less an arm, with the IK or without. What tells is when it pulls.
LabTask AlsLocomotionCheck::check_mantle_hands() {
	co_await open("mantle hand IK (prototype-only, not an ALS mechanism)");
	co_await mantles(0.0, 2.6, true);
	double early = -1.0, late = -1.0, most = 0.0;
	while (lab->mantling) {
		co_await lab_physics_frame(this);
		const double weight = lab->mantle_hands->weight, share = lab->mantle_time / lab->mantle_length;
		early = share < 0.1 && early < 0.0 ? weight : early;
		late = share > 0.8 ? MAX(late, weight) : late;
		most = MAX(most, weight);
	}
	report("IK weight stays low right after triggering, far from the ledge", early < 0.1, "weight=" + number(early));
	report("IK weight rises to meaningful strength once genuinely close", most > 0.5, "most=" + number(most));
	report("IK weight has faded back out by the very end (hands release)", late < 0.3, "max weight in final 20%=" + number(late));
	co_await close();
}

// --- the spine ---

// Degrees a bone turns about the world's up for a twist of so many.
double AlsLocomotionCheck::twist_of(const StringName &p_role, double p_degrees) {
	const auto yaw_with = [&](double p_twist) {
		lab->spine_twist->twist_yaw = Math::deg_to_rad(p_twist);
		lab->spine_twist->_process_modification_with_delta(STEP);
		const Vector3 side = (lab->skeleton->get_global_transform().basis * lab->skeleton->get_bone_global_pose(lab->facing->bone(lab->skeleton, p_role)).basis).get_column(0);
		return Math::atan2((double)side.x, (double)side.z);
	};
	const double before = yaw_with(0.0);
	return Math::rad_to_deg(Math::wrapf(yaw_with(p_degrees) - before, -Math_PI, Math_PI));
}

LabTask AlsLocomotionCheck::check_spine() {
	co_await open("spine twist (not used: see AlsSpineTwist)");
	const AlsSpineTwist *twist = lab->spine_twist;
	report("modifier is attached to the skeleton", twist->get_skeleton() == lab->skeleton, vformat("skeleton=%s", twist->get_skeleton()));
	report("modifier runs after the foot IK modifier", twist->get_index() > lab->foot_ik->get_index(), vformat("foot_ik=%d spine=%d", lab->foot_ik->get_index(), twist->get_index()));
	lab->rotation_mode = AlsLocomotionPrototype::LOOKING_DIRECTION;
	lab->body->set_global_position(Vector3(0.0, 0.0, 8.0));
	lab->set_yaw(0.0);
	lab->rotation_target_yaw = 0.0;
	lab->pivot->set_rotation(Vector3());
	co_await lab_physics_frames(this, 30);
	const struct {
		const char *role;
		double degrees, expected;
	} cases[] = { { "Spine", 60.0, 15.0 }, { "Spine1", 60.0, 30.0 }, { "Spine2", 60.0, 45.0 }, { "Spine2", -60.0, -45.0 } };
	for (const auto &one : cases) {
		const double got = twist_of(one.role, one.degrees);
		report(vformat("%s turns %.0f%% of the aim's %.0f deg, the same way", one.role, one.expected / one.degrees * 100.0, one.degrees), near_to(got, one.expected, 0.5), vformat("%.2f deg (expect %.1f)", got, one.expected));
	}
	lab->spine_twist->twist_yaw = 0.0;
	lab->pivot->set_rotation(Vector3(0.0, Math::deg_to_rad(60.0), 0.0));
	for (const auto mode : { AlsLocomotionPrototype::VELOCITY_DIRECTION, AlsLocomotionPrototype::LOOKING_DIRECTION }) {
		lab->rotation_mode = mode;
		co_await lab_physics_frames(this, 5);
		report(vformat("%s leaves twist disabled", mode == AlsLocomotionPrototype::VELOCITY_DIRECTION ? "Velocity Direction" : "Looking Direction"), near_to(twist->twist_yaw, 0.0, 1e-5), vformat("twist_yaw=%.4f", twist->twist_yaw));
	}
	co_await close();
}

// --- the camera ---

LabTask AlsLocomotionCheck::check_camera() {
	co_await open("camera (ALSPlayerCameraManager::CustomCameraBehavior)");
	Camera3D *camera = lab->camera;
	const auto from_pivot = [&]() { return camera->get_global_position() - lab->third_person_pivot_target(); };
	const auto look = [this](double p_degrees) { lab->pivot->set_rotation(Vector3(0.0, Math::deg_to_rad(p_degrees), 0.0)); };
	report("camera is NOT parented to the body", !lab->body->is_ancestor_of(camera), vformat("parent=%s", camera->get_parent()->get_name()));
	report("FOV is ALS's ThirdPersonFOV 90", near_to(camera->get_fov(), 90.0), vformat("%.1f", camera->get_fov()));

	look(0.0);
	lab->rotation_mode = AlsLocomotionPrototype::VELOCITY_DIRECTION;
	co_await lab_physics_frames(this, 60);
	const Vector3 target = lab->third_person_pivot_target(), behind = from_pivot();
	report("pivot target is mid-body (Head/root midpoint)", target.y > 0.5 && target.y < 1.2, "y=" + number(target.y));
	report("camera sits ~3.25m behind the pivot (VD offset)", near_to(behind.z, 3.25, 0.25), "dz=" + number(behind.z));
	report("no sideways offset in Velocity Direction", near_to(behind.x, 0.0, 0.15), "dx=" + number(behind.x));
	lab->rotation_mode = AlsLocomotionPrototype::LOOKING_DIRECTION;
	co_await lab_physics_frames(this, 60);
	const Vector3 shoulder = from_pivot();
	report("Looking Direction pulls in to ~2.8m", near_to(shoulder.z, 2.80, 0.3), "dz=" + number(shoulder.z));
	report("Looking Direction offsets over the shoulder (+0.7m right)", shoulder.x > 0.4, "dx=" + number(shoulder.x));
	lab->rotation_mode = AlsLocomotionPrototype::VELOCITY_DIRECTION;
	co_await lab_physics_frames(this, 60);

	look(90.0);
	co_await lab_physics_frame(this);
	const double first = Math::rad_to_deg(lab->camera_lag_yaw);
	report("camera yaw LAGS one frame behind control yaw", Math::abs(first) < 89.0, vformat("%.2f deg after 1 frame", first));
	co_await lab_physics_frames(this, 60);
	const double settled = Math::rad_to_deg(lab->camera_lag_yaw);
	report("...and converges to it", near_to(settled, 90.0, 1.0), vformat("%.2f deg", settled));
	look(0.0);
	co_await lab_physics_frames(this, 60);

	StaticBody3D *wall = add_box_body(Vector3(8.0, 4.0, 0.5), Vector3(0.0, 2.0, 9.5));
	co_await lab_physics_frames(this, 30);
	const double walled = from_pivot().length();
	report("wall behind the camera pulls it in", walled < 2.0, vformat("dist=%.3f (unobstructed was ~3.3)", walled));
	wall->queue_free();
	co_await lab_physics_frames(this, 60);
	const double clear = from_pivot().length();
	report("...and it returns once the wall is gone", clear > 3.0, "dist=" + number(clear));
	co_await close();
}

// --- crouch, and how fast the jump's clip plays ---

LabTask AlsLocomotionCheck::check_crouch() {
	co_await open("crouch + jump play rate");
	const std::pair<double, double> rates[] = { { 0.0, 1.2 }, { 6.0, 1.5 }, { 3.0, 1.35 } };
	for (const auto &one : rates) {
		lab->body->set_velocity(Vector3(0.0, 0.0, -one.first));
		lab->set_jump_play_rate();
		const double got = tree_value("Airborne/JumpTimeScale/scale");
		report(vformat("jump play rate at %.0f m/s = %.2f", one.first, one.second), near_to(got, one.second, 0.001), vformat("%.4f", got));
	}
	lab->body->set_velocity(Vector3());
	lab->body->set_global_position(Vector3(0.0, 0.0, 8.0));
	co_await lab_physics_frames(this, 30);
	const double standing = head_height();
	const auto height = [this]() { return (double)lab->capsule->get_height(); };

	lab->set_crouching(true);
	report("crouch shrinks capsule to ALS 1.2m", near_to(height(), CROUCH_HEIGHT, 0.001), number(height()));
	report("capsule stays bottom-anchored at the feet", near_to(lab->collision->get_position().y, CROUCH_HEIGHT * 0.5, 0.001), "shape.y=" + number(lab->collision->get_position().y));
	report("crouched flag set", lab->crouching, vformat("%s", lab->crouching));
	co_await lab_physics_frames(this, 40); // (fewer, and the skeleton still has the old pose)
	const double crouched = head_height(), blend = tree_value("Grounded/StanceBlend/blend_amount");
	report("head lowers when crouched, so the camera pivot follows", crouched < standing - 0.05, vformat("%.3f -> %.3f m above the feet", standing, crouched));
	report("stance blend eases toward crouched", blend > 0.9, "blend=" + number(blend));
	lab->set_crouching(false);
	report("stands back up with headroom", !lab->crouching && near_to(height(), CAPSULE_HEIGHT, 0.001), "height=" + number(height()));

	StaticBody3D *ceiling = add_box_body(Vector3(4.0, 0.2, 4.0), Vector3(0.0, 1.4, 8.0)); // (room for the crouched capsule, not for the standing one)
	co_await lab_physics_frames(this, 20);
	lab->set_crouching(true);
	co_await lab_physics_frames(this, 20);
	lab->set_crouching(false);
	report("low ceiling BLOCKS standing up", lab->crouching, vformat("still crouched=%s", lab->crouching));
	report("...and capsule stayed crouched", near_to(height(), CROUCH_HEIGHT, 0.001), number(height()));
	ceiling->queue_free();
	co_await lab_physics_frames(this, 20);
	lab->set_crouching(false);
	report("...and stands once the ceiling is gone", !lab->crouching, vformat("crouched=%s", lab->crouching));
	co_await close();
}

// --- walk, run, sprint ---

// A sprint (6.5 m/s) is far outside the outer ring of the blend (3.75), where there is no clip to find: it stays on the ring and plays faster.
LabTask AlsLocomotionCheck::check_gaits() {
	co_await open("gait speeds + sprint blending");
	const auto now = [this]() { return Vector2(lab->body->get_velocity().x, lab->body->get_velocity().z).length(); }; // (it slows down in each frame, as nothing is pressed: compared with this, not with what was set)
	co_await drive(SPRINT_SPEED);
	const double sprint = blend_length();
	report("sprint blend position stays on the run ring", sprint <= RUN_SPEED + 0.01, vformat("|bp|=%.3f (run ring %.2f, sprint %.2f)", sprint, RUN_SPEED, SPRINT_SPEED));
	report("sprint blend position is not collapsed to idle", sprint > RUN_SPEED - 0.5, "|bp|=" + number(sprint));
	const std::pair<const char *, double> gaits[] = { { "run", RUN_SPEED }, { "walk", WALK_SPEED } };
	for (const auto &gait : gaits) {
		co_await drive(gait.second);
		const double at = blend_length();
		report(vformat("%s is NOT clamped - sits at its real speed", gait.first), near_to(at, now(), 0.05) && at < gait.second + 0.01, vformat("|bp|=%.3f actual=%.3f", at, now()));
	}
	co_await drive(SPRINT_SPEED);
	const double rate = tree_value("Grounded/GroundTimeScale/scale");
	report("play rate scales with speed while sprinting", rate > 1.0 && rate <= 3.0, number(rate));
	Input::get_singleton()->action_press("sprint");
	co_await drive(SPRINT_SPEED, 10);
	const double layer = tree_value("Grounded/SprintBlend/blend_amount");
	report("sprinting plays the sprint clip", layer > 0.5, "SprintBlend=" + number(layer));
	Input::get_singleton()->action_release("sprint");
	co_await drive(0.0);
	lab->body->set_velocity(Vector3());
	co_await lab_physics_frames(this, 20);
	const double idle = tree_value("Grounded/GroundTimeScale/scale");
	report("idle play rate never falls to 0 (would freeze the pose)", idle > 0.01, number(idle));
	co_await close();
}

// --- in the air ---

LabTask AlsLocomotionCheck::check_air_blend() {
	co_await open("airborne jump/fall blend eases (not a hard step)");
	report("blend range is smaller than a real jump's peak speed", AIR_BLEND_SPEED < JUMP_VELOCITY, vformat("range=%.2f jump_velocity=%.2f", AIR_BLEND_SPEED, JUMP_VELOCITY));
	const auto blend_at = [this](double p_speed) {
		const Vector3 now = lab->body->get_velocity();
		lab->body->set_velocity(Vector3(now.x, p_speed, now.z));
		lab->_physics_process(STEP);
		return tree_value("Airborne/AirBlend/blend_position");
	};
	Dictionary distinct;
	for (const double speed : { 1.0 * JUMP_VELOCITY, 0.5 * JUMP_VELOCITY, 0.5, 0.0, -0.5, -0.5 * JUMP_VELOCITY, -1.0 * JUMP_VELOCITY }) {
		distinct[Math::snapped(blend_at(speed), 0.01)] = true;
	}
	report("blend position takes more than 3 discrete values (a real ease)", distinct.size() > 3, vformat("%d distinct values across 7 velocities", distinct.size()));
	const double middle = blend_at(0.5), full = blend_at(JUMP_VELOCITY);
	report("mid-range velocity maps to itself, not a step", near_to(middle, 0.5), "velocity=0.50 -> blend=" + number(middle));
	report("full jump speed clamps to the range endpoint", near_to(full, AIR_BLEND_SPEED), vformat("blend=%.3f (range=%.2f)", full, AIR_BLEND_SPEED));
	co_await close();
}

LabTask AlsLocomotionCheck::check_jump() {
	co_await open("jump physics + air lean + land prediction");
	const auto at = [this](const char *p_label, const Ref<Curve> &p_curve, double p_x, double p_expected) {
		const double got = p_curve->sample(p_x);
		report(p_label, near_to(got, p_expected), vformat("%.4f", got));
	};
	at("lean curve: 0 at -40 (cutoff)", lab->lean_curve, -40.0, 0.0);
	at("lean curve: ~-0.932 at -22.52 (authored dip, NOT clamped to 0)", lab->lean_curve, -22.51931, -0.932240);
	at("lean curve: 1.0 at 0 (launch/apex)", lab->lean_curve, 0.0, 1.0);
	at("land curve: 1.0 at fraction 0", lab->land_curve, 0.0, 1.0);
	at("land curve: 0.0 at fraction 1", lab->land_curve, 1.0, 0.0);

	lab->body->set_global_position(Vector3(0.0, 5.0, 8.0));
	lab->facing->set_rotation(Vector3(0.0, lab->yaw(), 0.0));
	lab->body->set_velocity(Vector3(3.0, -3.0, 0.0));
	co_await lab_physics_frames(this, 30);
	const double roll = lab->facing->get_rotation().z;
	report("airborne lateral movement produces a non-zero roll", !near_to(roll, 0.0, 1e-5), vformat("rotation.z=%.4f rad", roll));
	lab->body->set_global_position(Vector3(0.0, 0.0, 8.0));
	lab->body->set_velocity(Vector3());
	co_await lab_physics_frames(this, 60);
	const Vector3 upright = lab->facing->get_rotation();
	report("lean decays back to upright once grounded", near_to(upright.z, 0.0) && near_to(upright.x, 0.0), vformat("rotation=(%.4f, %.4f)", upright.x, upright.z));

	lab->body->set_velocity(Vector3(lab->body->get_velocity().x, -1.0, lab->body->get_velocity().z));
	lab->update_air_lean(STEP);
	report("land prediction is 0 above the fall-speed cutoff", near_to(lab->land_prediction, 0.0, 1e-5), vformat("%.4f", lab->land_prediction));
	lab->body->set_global_position(Vector3(0.0, 1.0, 8.0));
	lab->body->set_velocity(Vector3(0.0, -8.0, 0.0));
	co_await lab_physics_frames(this, 3); // (is_on_floor() changes only with a move)
	report("land prediction is non-zero when falling fast near the ground", lab->land_prediction > 0.1, vformat("%.4f", lab->land_prediction));
	co_await close();
}

LabTask AlsLocomotionCheck::play() {
	verdict = "ALS_LOCOMOTION";
	co_await check_rotation();
	co_await check_mantle();
	co_await check_mantle_hands();
	co_await check_spine();
	co_await check_camera();
	co_await check_crouch();
	co_await check_gaits();
	co_await check_air_blend();
	co_await check_jump();
	finish();
}

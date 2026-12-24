// What the ledge lab measures while its script runs: every rendered frame from _process, and the final pose each time the skeleton publishes it.

#include "lab_climb_ledge_limits.h"
#include "lab_climb_native.h"

#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_point_query_parameters3d.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
double mm(double p_value) { // for the debug lines
	return Math::snapped(p_value, 0.001);
}
double cm(double p_value) {
	return Math::snapped(p_value, 0.01);
}
double over_top(double p_y) {
	return mm(p_y - LEDGE_WALL_TOP);
}
} // namespace

// The eye: whether it is inside the wall (first person), and how it moves while climbing.
void ClimbLedgeLab::measure_eye() {
	const Vector3 eye = player->head->get_global_position();
	Ref<PhysicsPointQueryParameters3D> point;
	point.instantiate();
	point->set_position(eye);
	point->set_collision_mask(1);
	if (player->camera->is_current() && !get_world_3d()->get_direct_space_state()->intersect_point(point, 1).is_empty()) {
		eye_inside++;
	}
	if (climb->state != PlayerClimb::FREE && eye_last != Vector3() && climb->_time > 0.3 && in({ "hang", "shimmy", "mantle" })) {
		const Vector3 step = eye - eye_last;
		eye_step_max = MAX(eye_step_max, (double)step.length());
		eye_jerk_max = MAX(eye_jerk_max, (double)(step - eye_step).length());
		eye_step = step;
	} else {
		eye_step = Vector3();
	}
	eye_last = eye;
}

// How far the fingers are from the ledge's top while the hands lie on it.
void ClimbLedgeLab::measure_fingers() {
	if (ledge_hands()->amount <= 0.95 || !in({ "hang", "shimmy" }) || climb->_time <= 0.4) { // (the first 0.4 s the hands are still arriving from below the lip)
		return;
	}
	const Dictionary gaps = ledge_hands()->debug_gap;
	const Array fingers = gaps.keys();
	for (int64_t i = 0; i < fingers.size(); i++) {
		const String finger = fingers[i];
		if (climb->_hand_lift(finger.get_slice("/", 0)) > 0.004) {
			continue; // (a hand that is moving to its next hold is lifted off the ledge)
		}
		const double gap = gaps[fingers[i]];
		if (debug && (gap < FINGER_GAP_MIN || gap > FINGER_GAP_MAX)) {
			UtilityFunctions::print("FINGER_GAP ", phase, " ", phase_frame, " ", finger, " ", mm(gap), " state ", climb->state, " time ", cm(climb->_time));
		}
		finger_low = MIN(finger_low, gap);
		finger_high = MAX(finger_high, gap);
	}
}

// How far a bent knee is behind its leg's line, away from the wall.
void ClimbLedgeLab::measure_knees() {
	if (!hanging() || !in({ "hang", "shimmy" })) {
		return;
	}
	const Dictionary bones = hands()->get_debug_bones();
	for (const char *side : { "Left", "Right" }) {
		const String upper = vformat("%sUpLeg", side), middle = vformat("%sLeg", side), lower = vformat("%sFoot", side);
		if (!bones.has(upper) || !bones.has(middle) || !bones.has(lower)) {
			continue;
		}
		const Vector3 hip = at(bones, upper), knee = at(bones, middle), foot = at(bones, lower), chord = foot - hip;
		if (chord.length() < 0.93 * (hip.distance_to(knee) + knee.distance_to(foot))) {
			const double along = CLAMP((double)(knee - hip).dot(chord) / MAX((double)chord.length_squared(), 0.0001), 0.0, 1.0);
			knee_back = MAX(knee_back, (double)(knee - (hip + chord * along)).z); // (the wall is at z < 0, the toes face -z)
		}
	}
}

// How far inside the wall the body's main bones and the wrists are (frames and the deepest, m): none should be.
void ClimbLedgeLab::measure_clipping() {
	if (in({ "settle", "run" })) {
		return;
	}
	Dictionary points = hands()->get_debug_bones().duplicate();
	const Dictionary wrists = hands()->get_debug_wrist();
	const Array sides = wrists.keys();
	for (int64_t i = 0; i < sides.size(); i++) {
		points[String("wrist_") + String(sides[i])] = wrists[sides[i]];
	}
	bool inside = false;
	const Array names = points.keys();
	for (int64_t i = 0; i < names.size(); i++) {
		const Vector3 place = points[names[i]];
		const double depth = MIN(MIN((double)place.y, LEDGE_WALL_TOP - place.y), MIN(MIN(LEDGE_WALL_HALF_WIDTH - Math::abs(place.x), 1.0 + place.z), -(double)place.z));
		if (debug && depth > 0.05 && place.y > 0.2 && in({ "mantle", "stand_grab" })) {
			UtilityFunctions::print("WALL_IN ", phase_frame, " ", names[i], " depth ", mm(depth), " at ", place, " lean ", cm(hands()->get_lean()), " w ", cm(hands()->get_weight()), " torso_turn ", mm(hands()->get_torso_turn()), " state ", climb->state, " stand ",
					climb->_stand_grab, " motion ", climb->get__motion());
		}
		if (depth > 0.03 && place.y > 0.2) { // (3 cm tolerance for the skin; the ground below is not the wall)
			inside = true;
			clip_worst = MAX(clip_worst, depth);
			const String tag = String(names[i]) + String("@") + phase;
			clip_bones[tag] = MAX((double)clip_bones.get(tag, 0.0), mm(depth));
		}
	}
	clip_frames += inside ? 1 : 0;
}

// --ledge-debug: the hands, the feet and the body in numbers, a line every few frames of each phase.
void ClimbLedgeLab::debug_lines() {
	const Dictionary targets = hands()->get_targets(), wrists = hands()->get_debug_wrist(), bones = hands()->get_debug_bones();
	const StringName left("left"), right("right");
	const Vector3 body = player->get_global_position(), wrist = at(wrists, right), target = at(targets, right), shoulder = at(bones, "RightArm");
	if (demo && phase.begins_with("demo_") && phase_frame % 45 == 0) {
		UtilityFunctions::print("DEMO_FEET ", phase, " f", phase_frame, " raised L ", cm(feet()->standing_height(left)), " R ", cm(feet()->standing_height(right)), " body_x ", cm(body.x));
	}
	if (phase == "shimmy" && phase_frame % 6 == 0) {
		UtilityFunctions::print("SHIMMY_ORDER f", phase_frame, " body ", cm(body.x), " L ", cm(shuffle()->along(left)), " R ", cm(shuffle()->along(right)), " phase ", shuffle()->phase(), " feet L ", cm(feet()->along(left)), " R ", cm(feet()->along(right)),
				" stepping ", feet()->stepping(), " steps ", feet()->get_steps());
		UtilityFunctions::print("SHIMMY_R ", phase_frame, " wrist_y ", over_top(wrist.y), " target_y ", over_top(target.y), " lift ", mm(shuffle()->lift(right)), " hop ", shuffle()->in_air(right), " reach ", mm(shoulder.distance_to(target)), "/", mm(hands()->arm_reach()),
				" w ", cm(hands()->get_weight()), " gap ", mm(ledge_hands()->debug_gap.get("right/Index", 0.0)));
	}
	if (pulling_up() && targets.has(right) && phase_frame % 3 == 0) {
		UtilityFunctions::print("MANTLE_R ", phase_frame, " w ", cm(hands()->get_weight()), " body_y ", cm(body.y), " wrist-target ", mm(wrist.distance_to(target)), " wrist_y ", cm(wrist.y), " shoulder-target ", target - shoulder, " arm ", cm(shoulder.distance_to(target)));
	}
	if (phase == "hang" && phase_frame == 25) {
		for (const auto &bone : final_bones) {
			UtilityFunctions::print("  FINAL ", bone.first, " y-top ", over_top(bone.second.y), " z ", mm(bone.second.z));
		}
		UtilityFunctions::print("  WRIST_L ", over_top(at(wrists, left).y), " target ", over_top(at(targets, left).y), " palm_len ", hands()->palm_length(), " hook ", ledge_hands()->hook);
		UtilityFunctions::print("LEDGE_HANDS amount ", ledge_hands()->amount, " plane ", ledge_hands()->plane_y, " gaps ", ledge_hands()->debug_gap);
	}
}

// --- the final pose ---

void ClimbLedgeLab::on_final_pose() {
	static const char *ROLES[] = { "LeftHand", "RightHand", "LeftHandIndex1", "LeftHandIndex2", "LeftHandIndex3", "LeftHandThumb1", "LeftHandThumb3", "LeftFoot", "RightFoot", "LeftToeBase", "RightToeBase", "LeftToe_End", "RightToe_End", "RightHandIndex1",
		"RightHandIndex2", "RightHandIndex3", "RightHandMiddle3", "RightHandPinky3", "RightHandThumb3", "LeftUpLeg", "RightUpLeg", "LeftLeg", "RightLeg" };
	for (const char *role : ROLES) {
		const int bone = player->skeleton->find_bone(player->body->resolve_bone_name(role));
		if (bone >= 0) {
			final_bones[role] = player->skeleton->get_global_transform().xform(player->skeleton->get_bone_global_pose(bone).origin);
		}
	}
	toe_depth();
	write_foot_log();
	// the hands on the platform's top through the pull-up: how high the wrists are above it while the body is still coming up (before the swing-over)
	if (pulling_up() && phase_frame >= 40 && player->get_global_position().y <= LEDGE_WALL_TOP - 0.55) {
		for (const char *role : { "LeftHand", "RightHand" }) {
			palm_float = MAX(palm_float, final_bones[role].y - LEDGE_WALL_TOP);
		}
	}
	adapt_motion();
	if (hanging()) { // the shimmy's human movement is there: the torso's twist, the hips' bounce, the head's turn
		const Dictionary motion = climb->get__motion();
		twist_peak = MAX(twist_peak, Math::abs((double)motion["twist"]));
		head_peak = MAX(head_peak, Math::abs(ledge_hands()->head_yaw));
		bob_low = MIN(bob_low, (double)motion["bob"]);
		bob_high = MAX(bob_high, (double)motion["bob"]);
	}
	control_flips();
	palm_report();
}

// How far the toes are inside the wall (m, positive: inside): its face is the plane z = 0.
void ClimbLedgeLab::toe_depth() {
	if (climb->state == PlayerClimb::FREE || !in({ "hang", "shimmy", "mantle", "leap", "drop", "demo_right", "demo_left", "demo_right2", "demo_pause", "demo_hang", "demo_up" })) {
		return;
	}
	for (const char *role : { "LeftToeBase", "RightToeBase", "LeftToe_End", "RightToe_End" }) {
		const auto toe = final_bones.find(role);
		if (toe == final_bones.end() || toe->second.y > LEDGE_WALL_TOP - 0.03 || toe->second.y < 0.1 || Math::abs(toe->second.x) > LEDGE_WALL_HALF_WIDTH) {
			continue;
		}
		const double depth = -toe->second.z - (toe->first.ends_with("End") ? 0.012 : 0.02); // (the toe's skin is about 1-2 cm round its bone)
		toe_worst = MAX(toe_worst, depth);
		toe_frames += depth > TOE_IN_DEEP ? 1 : 0;
		if (debug && depth > 0.01) {
			UtilityFunctions::print("TOE_IN ", phase, " f", phase_frame, " ", role, " depth ", mm(depth), " y ", cm(toe->second.y));
		}
	}
}

// While the first catch is adapting (not ready yet) the body must be doing something: the hands and feet travel, the body rises and settles.
void ClimbLedgeLab::adapt_motion() {
	if (!hanging() || adapted) {
		return;
	}
	if (climb->ready_for_input()) {
		adapted = adapting;
		return;
	}
	adapting = true;
	if (climb->_time < climb->_hang_blend) { // (the catch's own travel into the hang does not count: only the settling after it)
		return;
	}
	for (const char *role : { "LeftHand", "RightHand", "LeftFoot", "RightFoot" }) {
		const auto now = final_bones.find(role);
		if (now == final_bones.end()) {
			continue;
		}
		const auto last = adapt_last.find(role);
		const double step = last == adapt_last.end() ? 0.0 : (double)now->second.distance_to(last->second);
		if (step < 0.2) { // (not the catch's own travel into the hang)
			adapt_path[role] += step;
		}
		adapt_last[role] = now->second;
	}
	const double y = player->get_global_position().y;
	adapt_low = MIN(adapt_low, y);
	adapt_high = MAX(adapt_high, y);
}

// The pull-up's feedback values must move one way at a time: a value that reverses direction again and again is the shake. (--jitter prints them.)
void ClimbLedgeLab::control_flips() {
	if (!pulling_up()) {
		flip_last.clear();
		return;
	}
	const std::pair<const char *, double> values[] = { { "lean", climb->get__lean_asked() }, { "pull", climb->get__mantle_pull() }, { "slide", climb->get__slide_asked() }, { "drop", climb->get__drop_asked() } };
	for (const auto &one : values) {
		PackedFloat64Array &last = flip_last[one.first]; // (the value two frames ago and one frame ago)
		if (last.size() < 2) {
			last.resize(2);
			last.fill(one.second);
			continue;
		}
		if ((one.second - last[1]) * (last[1] - last[0]) < -0.00001) {
			flips[one.first] = (int)flips.get(one.first, 0) + 1;
		}
		last[0] = last[1];
		last[1] = one.second;
	}
	if (lab_flag("--jitter")) {
		const Vector3 wrist = final_bones["RightHand"], body = player->get_global_position();
		UtilityFunctions::print("JIT f", phase_frame, " lean ", mm(hands()->get_lean()), " asked ", mm(values[0].second), " pull ", mm(values[1].second), " slide ", mm(values[2].second), " drop ", mm(values[3].second), " by ", mm(body.y), " bz ", mm(body.z), " wrist ",
				mm(wrist.x), " ", mm(wrist.y), " ", mm(wrist.z));
	}
}

// The right hand's height over the platform's top in the pull-up: the wrist bone, the knuckle, the fingertips (m).
void ClimbLedgeLab::palm_report() {
	if (!debug || !pulling_up() || phase_frame % 3 != 0) {
		return;
	}
	String line = vformat("PALM f%d body_y %.2f", phase_frame, player->get_global_position().y);
	for (const String role : { "RightHand", "RightHandIndex1", "RightHandIndex2", "RightHandIndex3", "RightHandMiddle3", "RightHandPinky3", "RightHandThumb3" }) {
		if (final_bones.count(role) > 0) {
			line += vformat(" %s %.3f", role.replace("RightHand", ""), final_bones[role].y - LEDGE_WALL_TOP);
		}
	}
	const StringName right("right");
	UtilityFunctions::print(line, " lean ", cm(hands()->get_lean()), " drop ", cm(climb->get__drop_asked()), " target_y ", over_top(at(hands()->get_targets(), right).y), " ledge_y ", mm(at(climb->_ledge, "point").y), " hold_y ",
			over_top(at(climb->_hold_targets, right).y), " debug_wrist_y ", over_top(at(hands()->get_debug_wrist(), right).y));
}

// --foot-log=PATH: one CSV line per published pose with every leg joint (after all modifiers), the foot IK's targets and weights, and the legs' state: where the
// legs shake can be read from it.
void ClimbLedgeLab::write_foot_log() {
	static const char *LEGS[] = { "LeftUpLeg", "LeftLeg", "LeftFoot", "LeftToeBase", "LeftToe_End", "RightUpLeg", "RightLeg", "RightFoot", "RightToeBase", "RightToe_End" };
	if (foot_log.is_null()) {
		const String path = lab_argument("--foot-log");
		if (path.is_empty()) {
			return;
		}
		foot_log = FileAccess::open(path, FileAccess::WRITE);
		if (foot_log.is_null()) {
			return;
		}
		String header = "frame,phase,state,stance,stepping,foot_w,ik_blend,shimmy_lift";
		for (const char *role : LEGS) {
			header += vformat(",%s_x,%s_y,%s_z", role, role, role);
		}
		foot_log->store_line(header + String(",target_left_x,target_left_y,target_left_z,target_right_x,target_right_y,target_right_z"));
	}
	const auto place = [](const Vector3 &p_at) { return vformat(",%.5f,%.5f,%.5f", p_at.x, p_at.y, p_at.z); };
	String row = vformat("%d,%s,%d,%.3f,%d,%.3f,%.3f,%.3f", foot_log_frames++, phase, climb->state, feet()->get_stance(), feet()->stepping() ? 1 : 0, hands()->get_foot_weight(), climb->_ik_blend, climb->get__shimmy_lift());
	for (const char *role : LEGS) {
		const auto bone = final_bones.find(role);
		row += place(bone == final_bones.end() ? Vector3() : bone->second);
	}
	row += place(at(hands()->get_foot_targets(), StringName("left")));
	row += place(at(hands()->get_foot_targets(), StringName("right")));
	foot_log->store_line(row);
}

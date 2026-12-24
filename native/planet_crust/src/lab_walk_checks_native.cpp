// The checks of the procedural walk lab on flat ground; those on stairs are in lab_walk_stair_checks_native.cpp.

#include "lab_walk_native.h"

#include "lab_check_native.h"

#include <algorithm>
#include <set>

using namespace godot;

namespace {
const int FLAT_MODES[] = { WALK_UAL, WALK_AIM, WALK_SPRINT, WALK_CROUCH };

const char *passed_word(bool p_ok) {
	return p_ok ? "PASS" : "FAIL";
}

double turn_between(const Transform3D &p_a, const Transform3D &p_b) {
	return lab_degrees_between(p_a.basis.get_rotation_quaternion(), p_b.basis.get_rotation_quaternion());
}

bool is_leg(const String &p_bone) {
	return p_bone.contains("Leg") || p_bone.contains("Foot") || p_bone.contains("Toe");
}

struct Worst { // the most of a figure, and where it was
	double value = 0.0;
	int frame = -1;
	String bone;
	void see(double p_value, int p_frame, const String &p_bone = String()) {
		if (p_value > value) {
			value = p_value;
			frame = p_frame;
			bone = p_bone;
		}
	}
};
} // namespace

bool WalkLab::begin_check() {
	const std::pair<const char *, Check> checks[] = {
		{ "--lab-check", &WalkLab::lab_check },
		{ "--moving-check", &WalkLab::moving_check },
		{ "--reference-check", &WalkLab::reference_check },
		{ "--profile-check", &WalkLab::profile_check },
		{ "--pose-match-check", &WalkLab::pose_match_check },
		{ "--flat-mesh-check", &WalkLab::flat_mesh_check },
		{ "--infinite-check", &WalkLab::infinite_check },
		{ "--toe-check", &WalkLab::toe_check },
		{ "--clip-check", &WalkLab::clip_check },
		{ "--natural-check", &WalkLab::natural_check },
		{ "--stair-check", &WalkLab::stair_check },
		{ "--course-check", &WalkLab::course_check },
		{ "--stair-source-report", &WalkLab::stair_source_report },
		{ "--contact-report", &WalkLab::contact_report },
		{ "--source-report", &WalkLab::source_report },
	};
	for (const auto &one : checks) {
		if (lab_flag(one.first)) {
			task = run_check(one.second);
			return true;
		}
	}
	return false;
}

LabTask WalkLab::run_check(Check p_check) {
	co_await lab_physics_frame(this);
	const bool ok = co_await (this->*p_check)();
	get_tree()->quit(ok ? 0 : 1);
}

// The walk that is made, in place: the leading foot lands ahead with a bent knee, already lifted before it touches and still after; no joint jumps.
LabValue<bool> WalkLab::lab_check() {
	style_box->set_pressed(false); // (the plain walk: its foot is flat from the first frame)
	co_await lab_physics_frame(this);
	playing = false;
	const int left_foot = WALK_ANKLE;
	Vector3 at[4];
	const double frames[4] = { 15.0, 45.0, 0.0, 30.0 };
	for (int i = 0; i < 4; i++) {
		set_frame(frames[i]);
		co_await lab_physics_frame(this);
		at[i] = walk->joints[left_foot];
	}
	const bool moved = at[0].distance_to(at[1]) > 0.02, forward = at[3].z < at[2].z - 0.05; // (the model looks along -Z)
	struct Foot {
		double before = 0.0, contact = 0.0, stance = 0.0, flex = 0.0, error = 0.0;
	} feet[2];
	Quaternion last[WALK_JOINTS];
	double last_flex[2] = {}, flex_change = 0.0;
	Worst turn;
	for (int now = 0; now <= FRAMES; now++) {
		set_frame(now);
		co_await lab_physics_frame(this);
		for (int side = 0; side < 2; side++) {
			const double toe = walk->joints[side * 4 + WALK_TOE].y;
			const WalkLabModifier::Side &seen = walk->seen[side];
			const int since = now - side * 30;
			if (since == 20) {
				feet[side].before = toe;
			} else if (since == 24) {
				feet[side].contact = toe;
				feet[side].flex = seen.knee_flex;
				feet[side].error = seen.target_error;
			} else if (since == 30) {
				feet[side].stance = toe;
			}
			flex_change = now > 0 ? MAX(flex_change, Math::abs(seen.knee_flex - last_flex[side])) : 0.0;
			last_flex[side] = seen.knee_flex;
		}
		for (int i = 0; i < WALK_JOINTS; i++) {
			if (now > 0) {
				turn.see(lab_degrees_between(walk->joint_rotations[i], last[i]), now, WALK_JOINT_NAMES[i]);
			}
			last[i] = walk->joint_rotations[i];
		}
	}
	bool ok = moved && forward && turn.value < 6.0 && flex_change < 8.0;
	for (const Foot &foot : feet) {
		ok = ok && foot.flex > 20.0 && foot.error < 0.005 && foot.before > foot.stance + 0.02 && Math::abs(foot.contact - foot.stance) < 0.002;
	}
	UtilityFunctions::print(vformat("PROCEDURAL_WALK_LAB_CHECK %s joints=%d moved=%s forward=%s worst_joint=%.2fdeg@f%d %s knee_change=%.2fdeg contact_flex=%.1f/%.1fdeg contact_y=%.3f/%.3f", passed_word(ok), WALK_JOINTS, moved, forward,
			turn.value, turn.frame, turn.bone, flex_change, feet[0].flex, feet[1].flex, feet[0].contact, feet[1].contact));
	co_return ok;
}

LabValue<bool> WalkLab::contact_report() {
	const std::set<int> close = { 27, 28, 29, 31, 32, 57, 58, 59, 61, 62 };
	playing = false;
	for (int now = 0; now <= 75; now++) {
		set_frame(now);
		co_await lab_physics_frame(this);
		if (now % 5 == 0 || close.count(now) > 0) {
			String line = vformat("CONTACT f%d", now);
			for (int side = 0; side < 2; side++) {
				line += vformat(" %s toe=%.3f ankle=%.3f knee=%.1f err=%.3f", side == 0 ? "L" : "R", walk->joints[side * 4 + WALK_TOE].y, walk->joints[side * 4 + WALK_ANKLE].y, walk->seen[side].knee_flex, walk->seen[side].target_error);
			}
			UtilityFunctions::print(line);
		}
	}
	co_return true;
}

// Moving: a planted foot stays where it is.
LabValue<bool> WalkLab::moving_check() {
	co_await lab_physics_frame(this);
	set_moving(true);
	double error = 0.0, turn = 0.0;
	int samples = 0;
	Quaternion last[WALK_JOINTS];
	for (int now = 0; now < 180; now++) {
		co_await lab_physics_frame(this);
		for (int side = 0; now > 60 && side < 2; side++) {
			if (walk->has_plant(side)) {
				error = MAX(error, (double)walk->joints[side * 4 + WALK_ANKLE].distance_to(walk->asked(side)));
				samples++;
			}
		}
		for (int i = 0; i < WALK_JOINTS; i++) {
			turn = now > 0 ? MAX(turn, lab_degrees_between(walk->joint_rotations[i], last[i])) : 0.0;
			last[i] = walk->joint_rotations[i];
		}
	}
	const double z = character->get_global_position().z;
	const bool ok = z < -1.5 && samples > 60 && error < 0.02 && turn < 12.0;
	UtilityFunctions::print(vformat("PROCEDURAL_WALK_MOVING_CHECK %s distance=%.2fm samples=%d plant_error=%.4fm worst_joint=%.2fdeg", passed_word(ok), Math::abs(z), samples, error, turn));
	co_return ok;
}

// The walk that is made, with its style: the shoes are on the ground and do not slide, no joint snaps, the head is steadier than the chest, no two steps are the same, and it can be told again.
LabValue<bool> WalkLab::natural_check() {
	constexpr int CYCLES = 16, SETTLED = 60;
	WalkShoes shoes;
	shoes.prepare(character, skeleton);
	const int chest = walk_bone(skeleton, "Spine2"), head = walk_bone(skeleton, "Head");
	const int hands[2] = { walk_bone(skeleton, "LeftHand"), walk_bone(skeleton, "RightHand") }, shoulders[2] = { walk_bone(skeleton, "LeftArm"), walk_bone(skeleton, "RightArm") };
	walk->style.glance = 0.0; // (looked at apart: a look is not a shake)
	const double travel_speed = walk->travel() * speed;
	std::vector<Transform3D> told, last;
	bool all = true, same = false;
	for (int run = 0; run < 2; run++) {
		set_moving(true);
		Worst turn;
		double low = INFINITY, low_at = 0.0, gap = 0.0, slide = 0.0, error = 0.0, straight = 180.0, bent = 0.0, chest_low = INFINITY, chest_high = -INFINITY, head_low = INFINITY, head_high = -INFINITY;
		std::vector<double> swings[2], strides[2];
		double ahead[2] = { -INFINITY, -INFINITY }, behind[2] = { INFINITY, INFINITY };
		Vector3 ball[2], landed[2];
		bool stood[2] = {};
		double jolt = 0.0, jolt_at = 0.0; // degrees a frame, that the knee's speed changes by in one: the shake of a leg
		double knee[2][2] = {};
		for (int now = 0; now < CYCLES * 60; now++) {
			co_await lab_physics_frame(this);
			const std::array<double, 2> feet = shoes.sample(skeleton, walk->poses);
			if (now >= SETTLED) {
				for (int side = 0; side < 2; side++) {
					if (feet[side] < low) {
						low = feet[side];
						low_at = Math::fposmod(walk->phase / Math_TAU + side * 0.5, 1.0);
					}
				}
				const auto heading = [&](int p_bone) { return Math::rad_to_deg((walk->poses[p_bone].basis * skeleton->get_bone_global_rest(p_bone).basis.inverse()).get_euler().y); };
				chest_low = MIN(chest_low, heading(chest));
				chest_high = MAX(chest_high, heading(chest));
				head_low = MIN(head_low, heading(head));
				head_high = MAX(head_high, heading(head));
			}
			for (int bone = 0; !last.empty() && now > 0 && bone < (int)last.size(); bone++) {
				turn.see(turn_between(walk->poses[bone], last[bone]), now, skeleton->get_bone_name(bone));
			}
			last = walk->poses;
			for (int side = 0; side < 2; side++) {
				const double at = Math::fposmod(walk->phase / Math_TAU + side * 0.5, 1.0), stand = (at - WalkLabModifier::SWING) / (1.0 - WalkLabModifier::SWING);
				const bool stands = stand > 0.16; // (off its heel by now: the ball stays where it is until the foot leaves)
				const Vector3 toe = walk->joints[side * 4 + WALK_TOE];
				const double flex = walk->seen[side].knee_flex, change = Math::abs(flex - 2.0 * knee[side][0] + knee[side][1]);
				if (now >= SETTLED && change > jolt) {
					jolt = change;
					jolt_at = at;
				}
				knee[side][1] = knee[side][0];
				knee[side][0] = flex;
				if (now >= SETTLED) {
					error = MAX(error, walk->seen[side].target_error);
					straight = MIN(straight, walk->seen[side].knee_flex);
					bent = MAX(bent, walk->seen[side].knee_flex);
					gap = stand > 0.0 ? MAX(gap, feet[side]) : gap;
					if (stands && stood[side]) {
						slide = MAX(slide, Vector2(toe.x - ball[side].x, toe.z - ball[side].z).length());
					}
				}
				if (stands && !stood[side]) {
					ball[side] = toe;
					if (now >= SETTLED) {
						strides[side].push_back(landed[side].distance_to(toe));
						swings[side].push_back(ahead[side] - behind[side]);
					}
					landed[side] = toe;
					ahead[side] = -INFINITY;
					behind[side] = INFINITY;
				}
				stood[side] = stands;
				const double hand = walk->poses[hands[side]].origin.z - walk->poses[shoulders[side]].origin.z;
				ahead[side] = MAX(ahead[side], hand);
				behind[side] = MIN(behind[side], hand);
			}
		}
		const auto spread = [](const std::vector<double> &p_values) { return *std::max_element(p_values.begin(), p_values.end()) - *std::min_element(p_values.begin(), p_values.end()); };
		const double swing_spread = MIN(spread(swings[0]), spread(swings[1])), stride_spread = MIN(spread(strides[0]), spread(strides[1]));
		const auto mean = [](const std::vector<double> &p_values) {
			double sum = 0.0;
			for (const double value : p_values) {
				sum += value;
			}
			return sum / p_values.size();
		};
		const double sides = Math::abs(mean(swings[0]) - mean(swings[1])); // m one hand swings more than the other
		if (run == 0) {
			told = last;
		} else {
			same = true;
			for (int bone = 0; bone < (int)last.size(); bone++) {
				same = same && last[bone].is_equal_approx(told[bone]);
			}
		}
		const bool ok = low >= -0.004 && gap <= 0.03 && slide < 0.012 && error < 0.005 && turn.value < 12.0 && jolt < 3.0 && straight > 3.0 && bent > 45.0 && bent < 80.0 && head_high - head_low < (chest_high - chest_low) * 0.7 && swing_spread > 0.02 && sides > 0.03 &&
				stride_spread > 0.01 && (run == 0 || same);
		all = all && ok;
		UtilityFunctions::print(vformat("NATURAL_WALK %s speed=%.2fmps shoe_min=%.3fm@%.2f stand_gap=%.3fm slide=%.4fm target_error=%.4fm worst_joint=%.1fdeg %s@f%d knee=%.0f..%.0fdeg", passed_word(ok), travel_speed, low, low_at, gap, slide, error, turn.value,
				turn.bone, turn.frame, straight, bent) + vformat(" knee_jolt=%.2fdeg@%.2f", jolt, jolt_at) + vformat(" chest_turn=%.1fdeg head_turn=%.1fdeg hand_swing=%.2f/%.2fm swing_spread=%.3fm stride_spread=%.3fm sides=%.3fm told_again=%s", chest_high - chest_low, head_high - head_low, swings[0][0], swings[1][0], swing_spread, stride_spread, sides, run == 0 ? "-" : same ? "same" : "OTHER"));
	}
	// Other walkers: none may shake.
	const int seed = walk->style.seed;
	for (int other = seed + 1; other <= seed + 8; other++) {
		walk->style.seed = other;
		set_moving(true);
		double jolt = 0.0, straight = 180.0, knee[2][2] = {};
		for (int now = 0; now < 480; now++) {
			co_await lab_physics_frame(this);
			for (int side = 0; side < 2; side++) {
				const double flex = walk->seen[side].knee_flex;
				if (now >= SETTLED) {
					jolt = MAX(jolt, Math::abs(flex - 2.0 * knee[side][0] + knee[side][1]));
					straight = MIN(straight, flex);
				}
				knee[side][1] = knee[side][0];
				knee[side][0] = flex;
			}
		}
		const bool ok = jolt < 3.0 && straight > 3.0;
		all = all && ok;
		UtilityFunctions::print(vformat("NATURAL_WALK_OTHER seed=%d %s knee_jolt=%.2fdeg straightest=%.0fdeg", other, passed_word(ok), jolt, straight));
	}
	walk->style.seed = seed;
	// Every slider at each of its ends: the walk may look odd, but it holds together.
	for (const bool most : { false, true }) {
		for (const bool on : { false, true }) {
			for (Parameter &parameter : parameters) {
				parameter.slider->set_value(parameter.slider == speed_slider ? 1.0 : most ? parameter.slider->get_max() : parameter.slider->get_min());
			}
			set_moving(on);
			Worst turn;
			bool finite = true;
			for (int now = 0; now < 360; now++) {
				co_await lab_physics_frame(this);
				for (int bone = 0; bone < (int)walk->poses.size(); bone++) {
					finite = finite && walk->poses[bone].is_finite();
					if (now > 0) {
						turn.see(turn_between(walk->poses[bone], last[bone]), now, skeleton->get_bone_name(bone));
					}
				}
				last = walk->poses;
			}
			const bool ok = finite && turn.value < 30.0;
			all = all && ok;
			UtilityFunctions::print(vformat("NATURAL_WALK_ENDS %s %s %s finite=%s worst_joint=%.1fdeg %s@f%d", most ? "most" : "least", on ? "moving" : "in_place", passed_word(ok), finite, turn.value, turn.bone, turn.frame));
		}
	}
	co_return all;
}

LabValue<bool> WalkLab::reference_check() {
	bool all = true;
	const int arm = walk_bone(skeleton, "RightArm");
	for (int one = WALK_UAL; one < WALK_MODES; one++) {
		const std::vector<Transform3D> start = bank.sample_pose(one, 0.0), later = bank.sample_pose(one, Math_PI * 0.5);
		const double change = turn_between(start[arm], later[arm]);
		const bool ok = (int)start.size() == skeleton->get_bone_count() && change > 0.5;
		all = all && ok;
		UtilityFunctions::print(vformat("PROCEDURAL_REFERENCE %s %s len=%.3f arm_change=%.2fdeg", walk_mode_name(one), passed_word(ok), bank.clip(one)->get_length(), change));
	}
	co_return all;
}

LabValue<bool> WalkLab::profile_check() {
	std::vector<int> bones;
	for (const char *name : { "Hips", "Spine", "Spine1", "Spine2", "Head", "LeftShoulder", "LeftArm", "LeftForeArm", "LeftHand", "RightShoulder", "RightArm", "RightForeArm", "RightHand", "LeftUpLeg", "LeftLeg", "LeftFoot", "LeftToeBase",
				 "RightUpLeg", "RightLeg", "RightFoot", "RightToeBase" }) {
		bones.push_back(walk_bone(skeleton, name));
	}
	bool all = true;
	for (int one = WALK_UAL; one < WALK_MODES; one++) {
		select_mode(one);
		playing = walk->on_stair; // (its feet go to treads: it has to walk to them)
		Worst step, off, upper;
		std::vector<Transform3D> last;
		for (int now = 0; now <= FRAMES; now++) {
			if (!playing) {
				set_frame(now);
			}
			co_await lab_physics_frame(this);
			for (const int bone : bones) {
				const String name = skeleton->get_bone_name(bone);
				const double difference = turn_between(walk->poses[bone], reference_skeleton->get_bone_global_pose(bone));
				off.see(difference, now, name);
				if (!is_leg(name)) {
					upper.see(difference, now, name);
				}
				if (!last.empty()) {
					step.see(turn_between(walk->poses[bone], last[bone]), now, name);
				}
			}
			last = walk->poses;
		}
		const bool ok = step.value < 20.0 && upper.value < 2.0;
		all = all && ok;
		UtilityFunctions::print(vformat("PROCEDURAL_PROFILE %s %s max_step=%.2fdeg %s@f%d max_pose_diff=%.2fdeg %s upper_diff=%.2fdeg %s", walk_mode_name(mode), passed_word(ok), step.value, step.bone, step.frame, off.value, off.bone,
				upper.value, upper.bone));
	}
	co_return all;
}

// The flat clips, every bone of every frame: in place the pose is the clip's; moving, the legs only leave it to hold the planted feet, and the sprint's feet are never held in the air.
LabValue<bool> WalkLab::pose_match_check() {
	const int hips = walk_bone(skeleton, "Hips"), technical_root = walk_bone(skeleton, "Root");
	bool all = true;
	for (const int one : FLAT_MODES) {
		const bool sprint = one == WALK_SPRINT;
		select_mode(one);
		for (const bool on : { false, true }) {
			set_moving(on);
			playing = on;
			Worst turn, leg_step, contact;
			double position = 0.0, clearance_step = 0.0, upper_turn = 0.0, upper_position = 0.0, source_step = 0.0, last_clearance = 0.0, contact_root = 0.0;
			Vector3 contact_target;
			int held = 0, airborne = 0, airborne_held = 0;
			std::vector<Transform3D> last, last_source;
			for (int now = 0; now < FRAMES; now++) {
				if (!on) {
					set_frame(now);
				}
				co_await lab_physics_frame(this);
				const std::vector<Transform3D> &poses = walk->poses;
				const std::vector<Transform3D> source = walk_global_poses(reference_skeleton);
				const double clearance = bank.floor_clearance(one, walk->phase);
				clearance_step = now > 0 ? MAX(clearance_step, Math::abs(clearance - last_clearance)) : 0.0;
				last_clearance = clearance;
				for (int bone = 0; bone < (int)poses.size(); bone++) {
					const String name = skeleton->get_bone_name(bone);
					const double off = turn_between(poses[bone], source[bone]);
					const double away = bone == technical_root ? 0.0 : (double)((poses[bone].origin - poses[hips].origin) - (source[bone].origin - source[hips].origin)).length();
					turn.see(off, now, name);
					position = MAX(position, away);
					if (!is_leg(name)) {
						upper_turn = MAX(upper_turn, off);
						upper_position = MAX(upper_position, away);
					} else if (!last.empty()) {
						leg_step.see(turn_between(poses[bone], last[bone]), now, name);
						source_step = MAX(source_step, turn_between(source[bone], last_source[bone]));
					}
				}
				for (int side = 0; side < 2; side++) {
					if (bank.shoe_low(one, walk->phase, side) + clearance > (sprint ? 0.12 : 0.04)) {
						airborne++;
						airborne_held += bank.contact_weight(one, side, Math::fposmod(walk->phase / Math_TAU, 1.0)) > 0.001 ? 1 : 0;
					}
					if (walk->seen[side].contact >= 0.999) { // (while it goes in and out it is on purpose between the two; leg_step has that)
						held++;
						if (walk->seen[side].target_error > contact.value) {
							contact_root = skeleton->get_global_position().z;
							contact_target = walk->source_target(side);
						}
						contact.see(walk->seen[side].target_error, now, WALK_SIDES[side]);
					}
				}
				last = poses;
				last_source = source;
			}
			const bool ok = clearance_step < 0.04 &&
					(on ? upper_turn < 2.0 && upper_position < 0.02 && contact.value < 0.025 && leg_step.value < (sprint ? source_step + 5.0 : 20.0) && held >= (sprint ? 8 : FRAMES / 2) && (!sprint || airborne_held == 0)
						: turn.value < 2.0 && position < 0.02);
			all = all && ok;
			UtilityFunctions::print(vformat("POSE_MATCH %s %s %s bones=%d frames=%d rotation=%.3fdeg %s@f%d position=%.4fm clearance_step=%.4fm upper=%.3fdeg/%.4fm contact=%.4fm leg_step=%.2fdeg ", walk_mode_name(one),
											on ? "moving" : "in_place", passed_word(ok), skeleton->get_bone_count(), FRAMES, turn.value, turn.bone, turn.frame, position, clearance_step, upper_turn, upper_position, contact.value, leg_step.value) +
					vformat("source_leg_step=%.2fdeg step_at=%s@f%d planted=%d airborne_weighted=%d/%d worst_contact=f%d/%s root_z=%.3fm target_z=%.3fm target_y=%.3fm", source_step, leg_step.bone, leg_step.frame, held, airborne_held, airborne,
							contact.frame, contact.bone, contact_root, contact_target.z, contact_target.y));
		}
	}
	const bool off_ok = co_await contact_off_check();
	co_return all && off_ok;
}

// With the contact slider at 0 the moving walk is the clip.
LabValue<bool> WalkLab::contact_off_check() {
	const double kept = walk->contact_ik;
	walk->contact_ik = 0.0;
	select_mode(WALK_UAL);
	playing = true;
	const int hips = walk_bone(skeleton, "Hips"), technical_root = walk_bone(skeleton, "Root");
	Worst turn;
	double position = 0.0, weight = 0.0;
	for (int now = 0; now < 60; now++) {
		co_await lab_physics_frame(this);
		const std::vector<Transform3D> &poses = walk->poses;
		const std::vector<Transform3D> source = walk_global_poses(reference_skeleton);
		for (int bone = 0; bone < (int)poses.size(); bone++) {
			turn.see(turn_between(poses[bone], source[bone]), now, skeleton->get_bone_name(bone));
			if (bone != technical_root) {
				position = MAX(position, (double)((poses[bone].origin - poses[hips].origin) - (source[bone].origin - source[hips].origin)).length());
			}
		}
		weight = MAX(weight, MAX(walk->seen[0].contact, walk->seen[1].contact));
	}
	walk->contact_ik = kept;
	const bool ok = turn.value < 2.0 && position < 0.02 && weight < 0.001;
	UtilityFunctions::print(vformat("CONTACT_IK_OFF %s frames=60 rotation=%.3fdeg %s@f%d position=%.4fm weight=%.3f", passed_word(ok), turn.value, turn.bone, turn.frame, position, weight));
	co_return ok;
}

// The skinned shoes of the flat clips: never in the floor, and one of them on it half the time.
LabValue<bool> WalkLab::flat_mesh_check() {
	WalkShoes shoes;
	shoes.prepare(character, skeleton);
	bool all = shoes.vertex_count > 100;
	for (const int one : FLAT_MODES) {
		select_mode(one);
		for (const bool on : { false, true }) {
			set_moving(on);
			playing = on;
			double lowest = INFINITY, highest = -INFINITY, worst_weight = 0.0;
			int touching = 0, worst_frame = -1, worst_side = -1;
			for (int now = 0; now < FRAMES; now++) {
				if (!on) {
					set_frame(now);
				}
				co_await lab_physics_frame(this);
				const std::array<double, 2> feet = shoes.sample(skeleton, walk->poses);
				const int side = feet[0] <= feet[1] ? 0 : 1;
				if (feet[side] < lowest) {
					lowest = feet[side];
					worst_frame = now;
					worst_side = side;
					worst_weight = walk->seen[side].contact;
				}
				highest = MAX(highest, feet[side]);
				touching += feet[side] <= 0.03 ? 1 : 0;
			}
			// (a walk always has a shoe on the ground; the crouch goes on its toes and the sprint flies: 58 and 45 of 120 with the default human)
			const int least = one == WALK_SPRINT ? 42 : (one == WALK_CROUCH ? 55 : 115);
			const bool ok = lowest >= 0.003 && touching >= least;
			all = all && ok;
			UtilityFunctions::print(vformat("FLAT_MESH %s %s %s vertices=%d min=%.3fm max_low=%.3fm contact_frames=%d/%d worst=f%d/side%d/weight%.2f", walk_mode_name(one), on ? "moving" : "in_place", passed_word(ok), shoes.vertex_count, lowest,
					highest, touching, FRAMES, worst_frame, worst_side, worst_weight));
		}
	}
	co_return all;
}

// The flat walks go on for ever: the floor, the other body and the camera follow, and the panel keeps its size.
LabValue<bool> WalkLab::infinite_check() {
	bool all = true;
	double walk_speed = 0.0;
	for (int one = WALK_ORIGINAL; one <= WALK_CROUCH; one++) {
		select_mode(one);
		if (one == WALK_ORIGINAL) {
			set_moving(true);
		}
		const bool stayed = moving;
		const double stride = travel_per_cycle(), metres_a_second = stride * speed;
		walk_speed = one == WALK_UAL ? metres_a_second : walk_speed;
		speed = 5.0; // (more than eight cycles in a short time)
		co_await lab_physics_frames(this, 2);
		Vector2 small = panel->get_size(), large = small;
		for (int now = 0; now < 180; now++) {
			co_await lab_physics_frame(this);
			small = small.min(panel->get_size());
			large = large.max(panel->get_size());
		}
		const Vector3 at = character->get_global_position(), view = camera->get_global_position() - at;
		const double gone = -at.z, floor_gap = Math::abs(at.z - floor->get_position().z);
		const bool follows = Math::abs(reference->get_global_position().z - at.z) < 0.001, side_view = view.x > 3.0 && Math::abs(view.z) < 0.1;
		const bool ok = playing && stayed && gone > 8.0 && floor_gap <= 0.5 && follows && large.distance_to(small) < 0.1 && side_view && marks->is_stable() && Math::abs(gone / travelled - stride) < 0.01 &&
				(one != WALK_SPRINT || metres_a_second > walk_speed * 2.0);
		all = all && ok;
		UtilityFunctions::print(vformat("INFINITE_WALK %s %s cycles=%.1f distance=%.2fm floor_gap=%.2fm reference_follows=%s panel_delta=%.1fpx panel_min=%s panel_max=%s side_view=%s stride=%.2fm speed=%.2fmps",
				one == WALK_ORIGINAL ? "original" : walk_mode_name(one), passed_word(ok), travelled, gone, floor_gap, follows, large.distance_to(small), small, large, side_view, stride, metres_a_second));
	}
	co_return all;
}

// The UAL walk's toes against the clip's.
LabValue<bool> WalkLab::toe_check() {
	select_mode(WALK_UAL);
	WalkShoes shoes, source_shoes;
	shoes.prepare(character, skeleton);
	source_shoes.prepare(reference, reference_skeleton);
	UtilityFunctions::print(vformat("TOE_MESH foot_vertices=%d source_vertices=%d", shoes.vertex_count, source_shoes.vertex_count));
	bool all = true;
	struct Toe {
		int frame, side;
		double y, source_y;
	};
	for (const bool on : { false, true }) {
		set_moving(on);
		playing = on;
		std::vector<Toe> toes;
		std::vector<double> low, source_low;
		double stance_gap = 0.0, foot_turn = 0.0;
		for (int now = 0; now < FRAMES; now++) {
			if (!on) {
				set_frame(now);
			}
			co_await lab_physics_frame(this);
			const std::array<double, 2> feet = shoes.sample(skeleton, walk->poses);
			const std::vector<Transform3D> source = walk_global_poses(reference_skeleton);
			const std::array<double, 2> source_feet = source_shoes.sample(reference_skeleton, source);
			low.push_back(MIN(feet[0], feet[1]));
			source_low.push_back(MIN(source_feet[0], source_feet[1]));
			for (int side = 0; side < 2; side++) {
				const int foot = walk_bone(skeleton, WALK_JOINT_NAMES[side * 4 + WALK_ANKLE]), toe = walk_bone(reference_skeleton, WALK_JOINT_NAMES[side * 4 + WALK_TOE]);
				const Toe at = { now, side, walk->joints[side * 4 + WALK_TOE].y, reference_skeleton->get_global_transform().xform(source[toe].origin).y };
				toes.push_back(at);
				if (Math::fposmod((walk->phase + side * Math_PI) / Math_TAU, 1.0) >= WalkLabModifier::SWING) {
					stance_gap = MAX(stance_gap, Math::abs(at.y - at.source_y));
				}
				foot_turn = MAX(foot_turn, turn_between(walk->poses[foot], source[foot]));
			}
		}
		std::sort(toes.begin(), toes.end(), [](const Toe &a, const Toe &b) { return a.y < b.y; });
		std::sort(low.begin(), low.end());
		std::sort(source_low.begin(), source_low.end());
		const char *way = on ? "moving" : "in_place";
		for (int i = 0; i < 8; i++) {
			UtilityFunctions::print(vformat("TOE %s f%d %s procedural=%.3f source=%.3f gap=%.3f", way, toes[i].frame, WALK_SIDES[toes[i].side], toes[i].y, toes[i].source_y, toes[i].y - toes[i].source_y));
		}
		const double sunk = MAX(0.0, low[0] - source_low[0]); // m the clip has the shoes of this body in the floor: they are lifted as much
		const bool ok = toes[0].y >= 0.013 && low[0] >= 0.004 && shoes.vertex_count > 100 && stance_gap < sunk + 0.01 && foot_turn < 1.0;
		all = all && ok;
		UtilityFunctions::print(vformat("TOE_CHECK %s %s min_y=%.3f min_mesh_y=%.3f source_mesh=%.3f stance_gap=%.3f foot_rotation=%.2fdeg", way, passed_word(ok), toes[0].y, low[0], source_low[0], stance_gap, foot_turn));
		if (!on) {
			UtilityFunctions::print(vformat("MESH_DISTRIBUTION source p50=%.3f p90=%.3f max=%.3f procedural p50=%.3f p90=%.3f max=%.3f", source_low[60], source_low[108], source_low[119], low[60], low[108], low[119]));
		}
	}
	co_return all;
}

// The clips themselves, with no ground and no legs solved: a joint that turns more than 30 degrees in a 60th of a second is a snap of the source.
LabValue<bool> WalkLab::clip_check() {
	constexpr double LIMIT = 30.0;
	bool all = true;
	for (int one = WALK_UAL; one < WALK_MODES; one++) {
		const auto &poses = bank.poses(one);
		const double frames_a_step = bank.clip(one)->get_length() / WalkBank::SAMPLES * 60.0;
		Worst worst, seam;
		for (int sample = 0; sample < WalkBank::SAMPLES; sample++) {
			const int next = (sample + 1) % WalkBank::SAMPLES;
			for (int bone = 0; bone < (int)poses[sample].size(); bone++) {
				const double step = turn_between(poses[sample][bone], poses[next][bone]) / frames_a_step;
				worst.see(step, sample, skeleton->get_bone_name(bone));
				if (next == 0) {
					seam.see(step, sample, skeleton->get_bone_name(bone));
				}
			}
		}
		const bool ok = worst.value <= LIMIT;
		all = all && ok;
		UtilityFunctions::print(vformat("CLIP_SMOOTHNESS %s %s worst=%.1fdeg/frame joint=%s sample=%d seam=%.1fdeg/frame seam_joint=%s len=%.3f limit=%.1f", walk_mode_name(one), passed_word(ok), worst.value, worst.bone, worst.frame, seam.value,
				seam.bone, bank.clip(one)->get_length(), LIMIT));
	}
	UtilityFunctions::print("CLIP_SMOOTHNESS_CHECK ", passed_word(all));
	co_return all;
}

// What clips the source files have.
LabValue<bool> WalkLab::source_report() {
	const auto first_track = [](const Ref<Animation> &p_clip) { return p_clip->get_track_count() > 0 ? String(p_clip->track_get_path(0)) : String("none"); };
	bool all = true;
	for (const String &path : { String("res://assets/animation/aim_walk/aim_walk.scn"), String("res://assets/models/universal_animation_library/UAL1_Standard.glb"),
				 String("res://assets/models/stair_clips/Walking Up The Stairs.fbx"), String("res://assets/models/stair_clips/Descending Stairs.fbx") }) {
		Node *root = lab_scene(path);
		const Skeleton3D *rig = root != nullptr ? Object::cast_to<Skeleton3D>(root->find_child("Skeleton3D", true, false)) : nullptr;
		const AnimationPlayer *player = root != nullptr ? Object::cast_to<AnimationPlayer>(root->find_child("AnimationPlayer", true, false)) : nullptr;
		if (rig == nullptr || player == nullptr) {
			UtilityFunctions::print("SOURCE_FAIL ", path);
			all = false;
		} else {
			for (const String &name : player->get_animation_list()) {
				if (!path.contains("UAL1") || name == "Sprint" || name == "Walk" || name == "Crouch_Fwd") {
					const Ref<Animation> clip = player->get_animation(name);
					UtilityFunctions::print(vformat("SOURCE %s clip=%s len=%.3f bones=%d tracks=%d first=%s root=%s", path.get_file(), name, clip->get_length(), rig->get_bone_count(), clip->get_track_count(), first_track(clip), player->get_root_node()));
				}
			}
		}
		if (root != nullptr) {
			memdelete(root);
		}
	}
	co_return all;
}

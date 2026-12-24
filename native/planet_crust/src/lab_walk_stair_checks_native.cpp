// The checks of the procedural walk lab on its stair and its course: the shoes one sees, not only the ankles' targets.

#include "lab_walk_native.h"

using namespace godot;

namespace {
struct Extreme { // the lowest (or highest) a shoe was, and where
	double value;
	int frame = -1, side = -1;
};

const char *passed_word(bool p_ok) {
	return p_ok ? "PASS" : "FAIL";
}
} // namespace

LabValue<bool> WalkLab::stair_check() {
	constexpr double LEAST_CLEARANCE = 0.001, MOST_GAP = 0.03; // m between the shoe and its tread
	WalkShoes shoes;
	shoes.prepare(character, skeleton);
	select_mode(WALK_STAIR_UP);
	const double start = character->get_global_position().y;
	Extreme plant_error = { 0.0 }, lowest = { INFINITY }, highest_planted = { -INFINITY };
	double turn = 0.0;
	int planted = 0, unsafe = 0;
	Quaternion last[WALK_JOINTS];
	for (int now = 0; now < 480; now++) {
		co_await lab_physics_frame(this);
		const std::array<double, 2> feet = shoes.sample(skeleton, walk->poses, [this](double p_z) { return walk->stair_height(p_z); });
		for (int side = 0; side < 2; side++) {
			if (feet[side] < lowest.value) {
				lowest = { feet[side], now, side };
			}
			if (walk->has_plant(side)) {
				if (feet[side] > highest_planted.value) {
					highest_planted = { feet[side], now, side };
				}
				const double error = walk->joints[side * 4 + WALK_ANKLE].distance_to(walk->plant(side));
				if (error > plant_error.value) {
					plant_error = { error, now, side };
				}
				planted++;
			}
		}
		const WalkStepPlan &plan = walk->plan();
		for (int i = 0; i < plan.size(); i++) {
			if (plan.at(i).target.distance_to(walk->safe_ankle(plan.at(i).target)) > 0.0001) {
				unsafe++;
				break;
			}
		}
		for (int i = 0; i < WALK_JOINTS; i++) {
			turn = now > 0 ? MAX(turn, lab_degrees_between(walk->joint_rotations[i], last[i])) : 0.0;
			last[i] = walk->joint_rotations[i];
		}
	}
	const double climbed = Math::abs(character->get_global_position().y - start);
	const bool ok = climbed > 0.6 && planted > 100 && plant_error.value < 0.03 && turn < 30.0 && lowest.value >= LEAST_CLEARANCE && highest_planted.value <= MOST_GAP && unsafe == 0 && marks->is_stable() && shoes.vertex_count > 100;
	UtilityFunctions::print(vformat("PROCEDURAL_STAIR stair_up %s elevation=%.2fm planted=%d plant_error=%.3fm@f%d/side%d max_joint_step=%.1fdeg shoe_min=%.3fm@f%d/side%d planted_gap_max=%.3fm@f%d/side%d vertices=%d unsafe_plan_frames=%d",
			passed_word(ok), climbed, planted, plant_error.value, plant_error.frame, plant_error.side, turn, lowest.value, lowest.frame, lowest.side, highest_planted.value, highest_planted.frame, highest_planted.side, shoes.vertex_count, unsafe));
	co_return ok;
}

// Every walk over the course: up, across and down again, with no joint that snaps. (Only the plain walk is held to how far an ankle goes in a frame: a sprint's goes 0.18 m.)
LabValue<bool> WalkLab::course_check() {
	WalkShoes shoes;
	shoes.prepare(character, skeleton);
	std::vector<int> modes = { WALK_UAL, WALK_AIM, WALK_SPRINT, WALK_CROUCH, WALK_STAIR_UP, WALK_STAIR_DOWN, WALK_ORIGINAL };
	if (lab_flag("--course-walk-only")) {
		modes = { WALK_UAL };
	} else if (lab_flag("--course-original-only")) {
		modes = { WALK_ORIGINAL };
	}
	const String only = lab_argument("--course-only"); // one gait by its name ("original" for the one that is made)
	bool all = true;
	for (const int one : modes) {
		if (!only.is_empty() && only != (one == WALK_ORIGINAL ? "original" : walk_mode_name(one))) {
			continue;
		}
		select_mode(one);
		const double before = character->get_global_position().z;
		spawn_course();
		const double ahead = before - course->start_z;
		double peak = -INFINITY, shoe_low = INFINITY, contact_gap = -INFINITY, ankle_step = 0.0, joint_step = 0.0;
		bool came_down = false, first = true;
		int frames = 0, low_frame = -1;
		String low_detail, gap_detail;
		Vector3 last_ankles[2];
		Quaternion last[WALK_JOINTS];
		while (frames < 1500) {
			co_await lab_physics_frame(this);
			skeleton->advance(0.0);
			const int now = frames++;
			const Vector3 at = character->get_global_position();
			peak = MAX(peak, (double)at.y);
			if (at.z < course->start_z) {
				const Vector3 ankles[2] = { walk->joints[WALK_ANKLE], walk->joints[4 + WALK_ANKLE] };
				for (int i = 0; i < WALK_JOINTS; i++) {
					joint_step = first ? 0.0 : MAX(joint_step, lab_degrees_between(last[i], walk->joint_rotations[i]));
					last[i] = walk->joint_rotations[i];
				}
				const WalkCourse *on = course.get();
				const std::array<double, 2> feet = shoes.sample(skeleton, walk->poses, [on](double p_z) { return on->support_height(p_z); }, ankles);
				for (int side = 0; side < 2; side++) {
					ankle_step = first ? 0.0 : MAX(ankle_step, (double)ankles[side].distance_to(last_ankles[side]));
					const WalkLabModifier::Side &seen = walk->seen[side];
					const Vector3 low = shoes.lowest[side];
					const auto detail = [&]() {
						return String(vformat("f%d side%d root=%s foot=%s ankle=%s phase=%.2f contact=%.2f required=%.3f error=%.3f hip=%s plan=%s drop=%.3f", now, side, at, low, ankles[side], Math::fposmod(walk->phase / Math_TAU, 1.0), seen.contact,
								bank.shoe_clearance_ankle(one, walk->phase, side, ankles[side].z, [on](double p_z) { return on->support_height(p_z); }), seen.target_error, walk->joints[side * 4 + WALK_HIP], walk->source_target(side),
								ankles[side].y - low.y));
					};
					if (feet[side] < shoe_low) {
						shoe_low = feet[side];
						low_frame = now;
						low_detail = detail();
					}
					if ((walk_is_flat(one) ? seen.contact >= 0.8 : walk->has_plant(side)) && feet[side] > contact_gap) {
						contact_gap = feet[side];
						gap_detail = detail();
					}
				}
				last_ankles[0] = ankles[0];
				last_ankles[1] = ankles[1];
				first = false;
			}
			came_down = came_down || (peak > 1.8 && at.y < 0.15);
			if (course->is_finished(at.z)) {
				break;
			}
		}
		const bool finished = course->is_finished(character->get_global_position().z);
		const bool route = Math::abs(ahead - WalkCourse::APPROACH) < 0.001 && peak > 1.8 && came_down && finished;
		const bool shoe = shoe_low >= -0.01 && contact_gap <= 0.03;
		const bool smooth = joint_step < 30.0 && (one != WALK_UAL || ankle_step < 0.08);
		all = all && route && shoe && smooth;
		UtilityFunctions::print(vformat("STAIR_COURSE %s route=%s shoe=%s smooth=%s ahead=%.2fm peak=%.2fm down=%s frames=%d finished=%s shoe_min=%.3fm@f%d contact_gap_max=%.3fm ankle_step_max=%.3fm joint_step_max=%.1fdeg", walk_mode_name(one),
				passed_word(route), passed_word(shoe), passed_word(smooth), ahead, peak, came_down, frames, finished, shoe_low, low_frame, contact_gap, ankle_step, joint_step));
		UtilityFunctions::print("STAIR_COURSE_DETAIL clip=", low_detail, " gap=", gap_detail);
	}
	co_return all;
}

// Do the stair clip's own feet fit the lab's treads? (No: that is why it is solved.)
LabValue<bool> WalkLab::stair_source_report() {
	WalkShoes source_shoes, shoes;
	source_shoes.prepare(reference, reference_skeleton);
	shoes.prepare(character, skeleton);
	select_mode(WALK_STAIR_UP);
	struct Seen {
		double low = INFINITY, high = -INFINITY, root_z = 0.0;
		int touching = 0, frame = -1;
		Vector3 foot;
		void see(double p_low, int p_frame, double p_root_z, const Vector3 &p_foot) {
			if (p_low < low) {
				low = p_low;
				frame = p_frame;
				root_z = p_root_z;
				foot = p_foot;
			}
			high = MAX(high, p_low);
			touching += p_low >= -0.01 && p_low <= 0.03 ? 1 : 0;
		}
		String text(const char *p_name) const {
			return vformat(" %s_min=%.3fm@f%d root_z=%.2f foot=(%.2f,%.2f,%.2f) %s_max=%.3fm %s_contact=%d", p_name, low, frame, root_z, foot.x, foot.y, foot.z, p_name, high, p_name, touching);
		}
	} source, made;
	double planted_low = INFINITY, swing_low = INFINITY;
	String planted_detail, swing_detail;
	int active = 0;
	for (int now = 0; now < 480; now++) {
		co_await lab_physics_frame(this);
		const double z = character->get_global_position().z;
		if (z > 1.1 || z < -3.2) {
			continue;
		}
		active++;
		const auto ground = [this](double p_z) { return walk->stair_height(p_z); };
		const std::array<double, 2> source_feet = source_shoes.sample(reference_skeleton, walk_global_poses(reference_skeleton), ground), feet = shoes.sample(skeleton, walk->poses, ground);
		const int source_side = source_feet[0] < source_feet[1] ? 0 : 1, made_side = feet[0] < feet[1] ? 0 : 1;
		source.see(source_feet[source_side], now, z, source_shoes.lowest[source_side]);
		made.see(feet[made_side], now, z, shoes.lowest[made_side]);
		for (int side = 0; side < 2; side++) {
			if (walk->has_plant(side) && feet[side] < planted_low) {
				planted_low = feet[side];
				planted_detail = vformat("f%d side%d foot=%s plant=%s", now, side, shoes.lowest[side], walk->plant(side));
			} else if (!walk->has_plant(side) && feet[side] < swing_low) {
				swing_low = feet[side];
				swing_detail = vformat("f%d side%d foot=%s", now, side, shoes.lowest[side]);
			}
		}
	}
	UtilityFunctions::print(vformat("STAIR_SOURCE up frames=%d", active) + source.text("source") + made.text("output") + vformat(" planted_min=%.3f swing_min=%.3f", planted_low, swing_low));
	UtilityFunctions::print("STAIR_OUTPUT_DETAIL plant=", planted_detail, " swing=", swing_detail);
	co_return true;
}

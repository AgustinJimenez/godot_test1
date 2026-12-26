// The natural walk of the procedural walk lab, held to its word: with every slider, while they are moved, and against a person's.

#include "lab_walk_check_tools.h"

#include <algorithm>

using namespace godot;

namespace {
constexpr double KNEE_JOLT = 3.0; // degrees a frame, that the speed of a knee may change by in one
constexpr double ANKLE_JOLT = 0.05; // m a frame, the same of an ankle in the world
constexpr double WOBBLE = 1.5; // degrees
constexpr int SETTLED = 60;
} // namespace

// The legs for some frames of the walk as it goes: p_from is the first that counts.
LabValue<WalkLegs> WalkLab::watch_legs(int p_from, int p_frames) {
	WalkLegs legs;
	double knee[2][2] = {}, extreme[2] = {};
	int way[2] = {}, turns[2] = {};
	Vector3 ankle[2][2];
	double ahead = 0.0;
	int counted = 0;
	for (int now = 0; now < p_frames; now++) {
		co_await lab_physics_frame(this);
		for (int side = 0; side < 2; side++) {
			const double flex = walk->seen[side].knee_flex, at = Math::fposmod(walk->phase / Math_TAU + side * 0.5, 1.0);
			const Vector3 foot = walk->joints[side * 4 + WALK_ANKLE];
			if (now >= p_from) {
				if (now > 1) {
					const double jolt = Math::abs(flex - 2.0 * knee[side][0] + knee[side][1]);
					if (jolt > legs.jolt) {
						legs.jolt = jolt;
						legs.jolt_at = at;
					}
					legs.ankle_jolt = MAX(legs.ankle_jolt, (double)(foot - ankle[side][0] * 2.0 + ankle[side][1]).length());
				}
				legs.error = MAX(legs.error, walk->seen[side].target_error);
				legs.straight = MIN(legs.straight, flex);
				ahead += foot.z - walk->joints[side * 4 + WALK_HIP].z;
				counted++;
				const Vector3 sole = walk->joints[side * 4 + WALK_TOE] - foot;
				const double pitch = Math::rad_to_deg(Math::asin(CLAMP((double)sole.normalized().y, -1.0, 1.0)));
				for (int i = 0; i < WalkLegs::MOMENTS; i++) {
					if (Math::abs(at - WalkLegs::MOMENT[i]) < 0.012) {
						legs.knee[i] += flex;
						legs.pitch[i] += pitch;
						legs.count[i]++;
					}
				}
				// Back and forth by more than can be seen, from just before a landing until the foot is under the body: it gives way once.
				if (at < 0.35 || at > 0.65) {
					way[side] = turns[side] = 0;
					extreme[side] = flex;
				} else if (way[side] >= 0 && flex < extreme[side] - WOBBLE) {
					turns[side] += way[side] > 0 ? 1 : 0;
					way[side] = -1;
					extreme[side] = flex;
				} else if (way[side] <= 0 && flex > extreme[side] + WOBBLE) {
					turns[side] += way[side] < 0 ? 1 : 0;
					way[side] = 1;
					extreme[side] = flex;
				} else {
					extreme[side] = way[side] > 0 ? MAX(extreme[side], flex) : way[side] < 0 ? MIN(extreme[side], flex) : extreme[side];
				}
				legs.turns = MAX(legs.turns, turns[side]);
			}
			knee[side][1] = knee[side][0];
			knee[side][0] = flex;
			ankle[side][1] = ankle[side][0];
			ankle[side][0] = foot;
		}
	}
	legs.behind = counted > 0 ? ahead / counted : 0.0; // (the model looks along -Z)
	for (int i = 0; i < WalkLegs::MOMENTS; i++) {
		legs.knee[i] /= MAX(1, legs.count[i]);
		legs.pitch[i] /= MAX(1, legs.count[i]);
	}
	co_return legs;
}

// The walk that is made, with its style: the shoes are on the ground and do not slide, no joint snaps, the head is steadier than the chest, no two steps are the same, and it can be told again.
LabValue<bool> WalkLab::natural_check() {
	constexpr int CYCLES = 16;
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
	// As a person's legs: degrees at the landing, half way through the stand, and as the other foot lands.
	set_moving(true);
	const WalkLegs shape = co_await watch_legs(SETTLED, 600);
	const bool person = shape.knee[0] > 8.0 && shape.knee[0] < 26.0 && shape.knee[1] > 8.0 && shape.knee[1] < 27.0 && shape.knee[2] < 27.0 && shape.pitch[2] < shape.pitch[1] - 5.0 && shape.turns <= 2 && MAX(shape.knee[4], shape.knee[5]) > shape.knee[0] + 4.0; // (the last: it takes the weight)
	all = all && person;
	UtilityFunctions::print(vformat("NATURAL_WALK_SHAPE %s knee_landing=%.0fdeg knee_standing=%.0fdeg knee_trailing=%.0fdeg heel_up_trailing=%.0fdeg landing_turns=%d taking_weight=%.0f/%.0f/%.0fdeg", passed_word(person), shape.knee[0], shape.knee[1], shape.knee[2], shape.pitch[1] - shape.pitch[2], shape.turns, shape.knee[3], shape.knee[4], shape.knee[5]));
	// Other walkers: none may shake.
	const int seed = walk->style.seed;
	for (int other = seed + 1; other <= seed + 8; other++) {
		walk->style.seed = other;
		set_moving(true);
		const WalkLegs legs = co_await watch_legs(SETTLED, 480);
		const bool ok = legs.jolt < KNEE_JOLT && legs.straight > 3.0 && legs.turns <= 2;
		all = all && ok;
		UtilityFunctions::print(vformat("NATURAL_WALK_OTHER seed=%d %s knee_jolt=%.2fdeg straightest=%.0fdeg landing_turns=%d", other, passed_word(ok), legs.jolt, legs.straight, legs.turns));
	}
	walk->style.seed = seed;
	const bool sliders = co_await natural_sliders(), moved = co_await natural_changes(), scrubbed = co_await natural_scrub(), stopped = co_await natural_stops(), turned = co_await natural_turns();
	co_return all && sliders && moved && scrubbed && stopped && turned;
}

// Each slider at both of its ends, the others as they are, and some strides between.
LabValue<bool> WalkLab::natural_sliders() {
	bool all = true;
	const int count = (int)parameters.size();
	for (int i = 0; i < count; i++) {
		if (parameters[i].value == &walk->amount || parameters[i].value == &walk->contact_ik) {
			continue; // (with no walk there is nothing to see; and it walks on flat ground)
		}
		const double low = parameters[i].slider->get_min(), high = parameters[i].slider->get_max();
		std::vector<double> values;
		values.push_back(low);
		values.push_back(high);
		if (parameters[i].value == &walk->stride) {
			values.push_back(0.20);
			values.push_back(0.28);
			values.push_back(0.36);
		}
		for (const double value : values) {
			parameters[i].slider->set_value(value);
			set_moving(true);
			const double pace = MAX(1.0, speed * 1.1);
			const WalkLegs legs = co_await watch_legs(40, MIN(400, (int)(200.0 / speed)));
			const bool ok = legs.jolt < 4.0 * pace * pace && legs.error < 0.008;
			all = all && ok;
			if (!ok || legs.jolt > KNEE_JOLT) {
				UtilityFunctions::print(vformat("NATURAL_WALK_SLIDER %s %s=%.2f knee_jolt=%.2fdeg@%.2f over_reach=%.1fmm", passed_word(ok), parameters[i].title, value, legs.jolt, legs.jolt_at, legs.error * 1000.0));
			}
			on_reset_parameters();
		}
	}
	UtilityFunctions::print(vformat("NATURAL_WALK_SLIDERS %s", passed_word(all)));
	co_return all;
}

// What is changed as it walks: nothing may jump, and the feet stay under the body.
LabValue<bool> WalkLab::natural_changes() {
	bool all = true;
	const char *const names[] = { "blend 1 to 0.5", "stride down", "stride up", "another variation", "steps between looks", "stairs in mid-step", "stairs in mid-step, the other foot" };
	const int count = (int)std::size(names);
	set_moving(true);
	const WalkLegs usual = co_await watch_legs(SETTLED, 240);
	for (int i = 0; i < count; i++) {
		if (i == 2) {
			slider_of(&walk->stride)->set_value(0.20);
		}
		set_moving(true);
		const WalkLegs before = co_await watch_legs(SETTLED, i == 6 ? 190 : 150);
		const bool blend = i == 0, course_now = i >= 5;
		const int head = walk_bone(skeleton, "Head");
		const Transform3D gaze = walk->poses[head];
		if (blend) {
			slider_of(&walk->amount)->set_value(0.5);
		} else if (i == 1) {
			slider_of(&walk->stride)->set_value(0.20);
		} else if (i == 2) {
			slider_of(&walk->stride)->set_value(0.42);
		} else if (i == 3) {
			on_new_variation();
		} else if (i == 4) {
			slider_of(&walk->style.glance_steps)->set_value(walk->style.glance_steps + 1.0);
		} else {
			spawn_course();
		}
		co_await lab_physics_frame(this);
		const double looked = turn_between(walk->poses[head], gaze);
		// (a smaller walk is another pose at once: only what follows counts)
		const WalkLegs after = co_await watch_legs(blend ? 3 : 0, course_now ? 70 : 240);
		const WalkLegs later = co_await watch_legs(0, course_now ? 1 : 150);
		const bool ok = after.ankle_jolt < MAX(ANKLE_JOLT, usual.ankle_jolt * 1.6) && after.jolt < (course_now ? 6.0 : 4.5) && looked < 4.0 && (course_now || Math::abs(later.behind - before.behind) < 0.08);
		all = all && ok;
		UtilityFunctions::print(vformat("NATURAL_WALK_CHANGE %s %s: ankle_jolt=%.1fcm (usual %.1f) knee_jolt=%.2fdeg@%.2f straightest=%.0fdeg over_reach=%.0fmm head=%.1fdeg feet_behind=%.2fm (before %.2f)", passed_word(ok), names[i], after.ankle_jolt * 100.0, usual.ankle_jolt * 100.0, after.jolt, after.jolt_at, after.straight, after.error * 1000.0, looked, later.behind, before.behind));
		walk->course = nullptr;
		course.reset();
		stairs->set_visible(false);
		walk->style.seed = 7;
		on_reset_parameters();
	}
	co_return all;
}

// In place, a frame is the same played to or gone to.
LabValue<bool> WalkLab::natural_scrub() {
	set_moving(false);
	double worst = 0.0;
	for (int time = 0; time < 4; time++) {
		playing = true;
		for (int now = 0; now < 97; now++) {
			co_await lab_physics_frame(this);
		}
		playing = false;
		const double there = laps * FRAMES + frame;
		co_await lab_physics_frame(this);
		const std::vector<Transform3D> played = walk->poses;
		for (int step = 0; step < 130; step++) { // (over the end of the timeline, and back)
			step_frame(step < 65 ? 1 : -1);
		}
		co_await lab_physics_frame(this);
		set_frame(there - laps * FRAMES);
		co_await lab_physics_frame(this);
		for (int bone = 0; bone < (int)played.size(); bone++) {
			worst = MAX(worst, turn_between(walk->poses[bone], played[bone]));
		}
	}
	const bool ok = worst < 0.05;
	UtilityFunctions::print(vformat("NATURAL_WALK_SCRUB %s worst=%.2fdeg", passed_word(ok), worst));
	co_return ok;
}

// He stops and sets off again, asked at moments all over a cycle, and asked again before he is done; with a few steps and with many.
LabValue<bool> WalkLab::natural_stops() {
	constexpr int MOMENTS = 8;
	struct Case {
		double steps, brace, stride;
		int again; // frames after which he is asked the other way, or 0: he stands first
	};
	const Case cases[] = { { 2, 0.3, 0.375, 0 }, { 4, 0.3, 0.375, 0 }, { 2, 0.1, 0.45, 0 }, { 1, 0.1, 0.375, 0 }, { 2, 0.3, 0.375, 25 }, { 2, 0.3, 0.375, 60 } };
	WalkShoes shoes;
	shoes.prepare(character, skeleton);
	const double glance = walk->style.glance;
	walk->style.glance = 0.0;
	bool all = true;
	int first[2] = {}; // starts with each foot
	for (const Case &one : cases) {
		Worst jolt, foot, error, slide, longest, turn, apart, twitch[2]; // (as he is told to go: with the next foot, and with the other)
		double low = INFINITY, straight = 180.0, still = 0.0, speed_left = 0.0, body_jolt = 0.0;
		String where;
		walk->style.start_steps = walk->style.stop_steps = one.steps;
		walk->style.brace = one.brace;
		walk->stride = one.stride;
		for (int moment = 0; moment < MOMENTS; moment++) {
			set_moving(true);
			double knee[2][2] = {};
			Vector3 ankle[2][2], ball[2], body_at[3];
			bool stood[2] = {}, done = false;
			std::vector<Transform3D> last;
			const int asked = 75 + moment * 9;
			int rested = -1, went = -1, next = -1, frame_count = one.again > 0 ? asked + one.again + 260 : 100000;
			for (int now = 0; now < frame_count && !done; now++) {
				if (now == asked) {
					on_stop_go();
				} else if (one.again > 0 && (now == asked + one.again || now == asked + one.again * 2)) {
					on_stop_go();
				} else if (one.again == 0 && rested >= 0 && now == rested + 80) {
					apart.see(Math::abs((double)walk->joints[WALK_ANKLE].z - walk->joints[4 + WALK_ANKLE].z), moment);
					speed_left = MAX(speed_left, (double)(body_at[0] - body_at[1]).length());
					still = MAX(still, MAX(walk->seen[0].knee_flex, walk->seen[1].knee_flex));
					on_stop_go();
					frame_count = now + 240;
					went = now;
					next = WalkPace::next_foot(travelled);
				}
				co_await lab_physics_frame(this);
				if (rested < 0 && now > asked && walk->pace.standing()) {
					rested = now;
					longest.see((now - asked) / 60.0, moment);
				}
				done = one.again == 0 && now > asked + 700 && rested < 0; // (he never stands)
				body_at[2] = body_at[1];
				body_at[1] = body_at[0];
				body_at[0] = walk->poses[walk_bone(skeleton, "Hips")].origin + Vector3(0.0, 0.0, -character->get_global_position().z);
				const std::array<double, 2> feet = shoes.sample(skeleton, walk->poses);
				for (int side = 0; side < 2; side++) {
					const double flex = walk->seen[side].knee_flex, at = Math::fposmod(walk->phase / Math_TAU + side * 0.5, 1.0);
					const Vector3 place = walk->joints[side * 4 + WALK_ANKLE], toe = walk->joints[side * 4 + WALK_TOE];
					if (now >= SETTLED) {
						const int since = now - asked;
						jolt.see(Math::abs(flex - 2.0 * knee[side][0] + knee[side][1]), since, vformat("@%.2f of %d", at, moment));
						foot.see((place - ankle[side][0] * 2.0 + ankle[side][1]).length(), since, vformat("@%.2f of %d", at, moment));
						error.see(walk->seen[side].target_error, since, vformat("@%.2f of %d", at, moment));
						if (flex < straight) {
							straight = flex;
							where = vformat("f%d@%.2f of %d", since, at, moment);
						}
						low = MIN(low, feet[side]);
						const bool stands = at > 0.5;
						if (stands && stood[side]) {
							slide.see(Vector2(toe.x - ball[side].x, toe.z - ball[side].z).length(), since, vformat("@%.2f of %d", at, moment));
						} else if (stands) {
							ball[side] = toe;
						}
						stood[side] = stands;
						if (now > SETTLED + 2) {
							body_jolt = MAX(body_jolt, (double)(body_at[0] - body_at[1] * 2.0 + body_at[2]).length());
						}
					}
					knee[side][1] = knee[side][0];
					knee[side][0] = flex;
					ankle[side][1] = ankle[side][0];
					ankle[side][0] = place;
				}
				for (int bone = 0; now > SETTLED && bone < (int)last.size(); bone++) {
					turn.see(turn_between(walk->poses[bone], last[bone]), now - asked, skeleton->get_bone_name(bone));
				}
				if (went == now) { // (the other foot or the same: nothing of him may show it)
					for (int bone = 0; bone < (int)last.size(); bone++) {
						twitch[WalkPace::next_foot(travelled) != next].see(turn_between(walk->poses[bone], last[bone]), moment, skeleton->get_bone_name(bone));
					}
					first[WalkPace::next_foot(travelled)]++;
				}
				last = walk->poses;
			}
			all = all && !done;
			if (!walk->pace.wanted) {
				walk->pace.wanted = true;
			}
		}
		const bool ok = jolt.value < 4.0 && foot.value < ANKLE_JOLT && error.value < 0.005 && straight > 3.0 && slide.value < 0.012 && low > -0.005 && apart.value < 0.01 && speed_left < 0.001 && still < 25.0 && turn.value < 12.0 && body_jolt < 0.004 && MAX(twitch[0].value, twitch[1].value) < 0.6;
		all = all && ok;
		UtilityFunctions::print(vformat("NATURAL_WALK_STOP %s steps=%d brace=%.1f stride=%.2f again=%d: knee_jolt=%.2fdeg f%d%s ankle_jolt=%.1fcm f%d%s over_reach=%.1fmm f%d%s straightest=%.1fdeg %s", passed_word(ok), (int)one.steps, one.brace, one.stride, one.again, jolt.value, jolt.frame, jolt.bone, foot.value * 100.0, foot.frame, foot.bone, error.value * 1000.0, error.frame, error.bone, straight, where) +
				vformat(" slide=%.1fmm f%d%s shoe_min=%.1fmm feet_apart=%.1fmm still_speed=%.2fmm standing_knee=%.1fdeg turn=%.1fdeg f%d %s body_jolt=%.2fmm longest=%.2fs", slide.value * 1000.0, slide.frame, slide.bone, low * 1000.0, apart.value * 1000.0, speed_left * 1000.0, still, turn.value, turn.frame, turn.bone, body_jolt * 1000.0, longest.value) + vformat(" twitch=%.2fdeg %s, other foot %.2fdeg %s", twitch[0].value, twitch[0].bone, twitch[1].value, twitch[1].bone));
	}
	const bool both = MIN(first[0], first[1]) >= 5;
	all = all && both;
	UtilityFunctions::print(vformat("NATURAL_WALK_FIRST_FOOT %s left=%d right=%d", passed_word(both), first[0], first[1]));
	on_reset_parameters();
	walk->style.glance = glance;
	set_moving(true);
	co_return all;
}

// He turns as he walks and as he stands, asked at moments all over a cycle: the feet do not slide or twist on the ground, cross or touch, and he ends the way he was asked to go.
LabValue<bool> WalkLab::natural_turns() {
	constexpr int MOMENTS = 6;
	struct Case {
		const char *name;
		double degrees, step;
		bool stands;
		double then; // degrees more, 25 frames later
		bool stops; // or sets off, at the same time
	};
	const Case cases[] = { { "left 90", 90, 30, false, 0, false }, { "right 45", -45, 30, false, 0, false }, { "round, sharp", 180, 45, false, 0, false }, { "left and back", 90, 30, false, -90, false }, { "left 90 and stop", 90, 30, false, 0, true },
		{ "on the spot, right 90", -90, 30, true, 0, false }, { "on the spot, round", 180, 45, true, 0, false }, { "set off to the left", 90, 30, true, 0, true } };
	WalkShoes shoes;
	shoes.prepare(character, skeleton);
	const double glance = walk->style.glance;
	walk->style.glance = 0.0;
	const int head = walk_bone(skeleton, "Head");
	bool all = true;
	for (const Case &one : cases) {
		Worst jolt, foot, error, slide, twist, turn, looks, done;
		double low = INFINITY, straight = 180.0, off = 0.0, near = INFINITY, crossed = INFINITY;
		String where, touched;
		walk->style.turn_step = one.step;
		for (int moment = 0; moment < MOMENTS; moment++) {
			set_moving(true);
			walk->style.turn_step = one.step;
			if (one.stands) {
				walk->stand();
				travelled = 0.45; // (both feet on the ground)
			}
			double knee[2][2] = {};
			Vector3 ankle[2][2], ball[2], sole[2];
			bool stood[2] = {};
			std::vector<Transform3D> last;
			Quaternion gaze[2];
			const int asked = 75 + moment * 12, frame_count = asked + 420;
			for (int now = 0; now < frame_count; now++) {
				if (now == asked) {
					walk->pace.turn(Math::deg_to_rad(one.degrees));
					if (one.stops) {
						walk->pace.wanted = !walk->pace.wanted;
					}
				} else if (one.then != 0.0 && now == asked + 25) {
					walk->pace.turn(Math::deg_to_rad(one.then));
				}
				co_await lab_physics_frame(this);
				const int since = now - asked;
				const Transform3D body_now = skeleton->get_global_transform();
				if (now > asked && done.frame < since && Math::abs(walk->pace.left_to_turn(travelled)) > 0.001) {
					done.see(since / 60.0, since);
				}
				const std::array<double, 2> feet = shoes.sample(skeleton, walk->poses);
				Vector3 own[2];
				for (int side = 0; side < 2; side++) {
					const double flex = walk->seen[side].knee_flex, at = Math::fposmod(walk->phase / Math_TAU + side * 0.5, 1.0);
					const Vector3 place = walk->joints[side * 4 + WALK_ANKLE], toe = walk->joints[side * 4 + WALK_TOE];
					Vector3 flat = toe - place;
					flat.y = 0.0;
					own[side] = body_now.affine_inverse().xform(place);
					if (now >= SETTLED) {
						const String when = vformat("@%.2f of %d", at, moment);
						jolt.see(Math::abs(flex - 2.0 * knee[side][0] + knee[side][1]), since, when);
						foot.see((place - ankle[side][0] * 2.0 + ankle[side][1]).length(), since, when);
						error.see(walk->seen[side].target_error, since, when);
						if (flex < straight) {
							straight = flex;
							where = vformat("f%d%s", since, when);
						}
						low = MIN(low, feet[side]);
						const bool stands = at > 0.5;
						if (stands && stood[side]) {
							slide.see(Vector2(toe.x - ball[side].x, toe.z - ball[side].z).length(), since, when);
							twist.see(Math::rad_to_deg(flat.angle_to(sole[side])), since, when);
						} else if (stands) {
							ball[side] = toe;
							sole[side] = flat;
						}
						stood[side] = stands;
					}
					knee[side][1] = knee[side][0];
					knee[side][0] = flex;
					ankle[side][1] = ankle[side][0];
					ankle[side][0] = place;
				}
				if (now >= SETTLED) {
					const double apart = Vector2(own[0].x - own[1].x, own[0].z - own[1].z).length();
					if (apart < near) {
						near = apart;
						touched = vformat("f%d of %d", since, moment);
					}
					crossed = MIN(crossed, (double)own[0].x - own[1].x);
				}
				const Quaternion now_gaze = walk->poses[head].basis.get_rotation_quaternion();
				if (now > SETTLED + 2) {
					looks.see(lab_degrees_between(now_gaze, gaze[0] * (gaze[1].inverse() * gaze[0])), since);
				}
				gaze[1] = gaze[0];
				gaze[0] = now_gaze;
				for (int bone = 0; now > SETTLED && bone < (int)last.size(); bone++) {
					turn.see(turn_between(walk->poses[bone], last[bone]), since, skeleton->get_bone_name(bone));
				}
				last = walk->poses;
			}
			const Vector3 ahead = skeleton->get_global_transform().basis.get_column(2);
			off = MAX(off, Math::abs(Math::fposmod(Math::rad_to_deg(Math::atan2((double)-ahead.x, (double)-ahead.z)) - one.degrees - one.then + 180.0, 360.0) - 180.0));
		}
		const bool ok = jolt.value < 4.5 && foot.value < ANKLE_JOLT && error.value < 0.005 && straight > 3.0 && slide.value < 0.012 && twist.value < 1.0 && low > -0.006 && near > 0.09 && off < 0.1 && turn.value < 12.0 && looks.value < 1.5;
		all = all && ok;
		UtilityFunctions::print(vformat("NATURAL_WALK_TURN %s %s: knee_jolt=%.2fdeg f%d%s ankle_jolt=%.1fcm f%d%s over_reach=%.1fmm f%d%s straightest=%.1fdeg %s slide=%.1fmm f%d%s", passed_word(ok), one.name, jolt.value, jolt.frame, jolt.bone, foot.value * 100.0, foot.frame, foot.bone, error.value * 1000.0, error.frame, error.bone, straight, where, slide.value * 1000.0, slide.frame, slide.bone) +
				vformat(" twist=%.2fdeg f%d%s shoe_min=%.1fmm ankles_nearest=%.1fcm %s crossed=%.1fcm heading_off=%.2fdeg turn=%.1fdeg f%d %s head_jolt=%.2fdeg f%d takes=%.1fs", twist.value, twist.frame, twist.bone, low * 1000.0, near * 100.0, touched, crossed * 100.0, off, turn.value, turn.frame, turn.bone, looks.value, looks.frame, done.value));
	}
	on_reset_parameters();
	walk->style.glance = glance;
	set_moving(true);
	co_return all;
}

// ToolAnalyzeV2Trace: the Foot IK v2 lab trace. It knows the v2 fields (tip clearance, reach decision, hips, pelvis drop, animation, modifiers).
//
// Flags:
//   --trace <path>    JSONL file (default user://foot_ik_v2.jsonl)
//   --check           read user://foot_ik_v2_check.jsonl (the headless checks' trace) instead
//   --from <F> --to <F>   frame window (physics frame numbers); default whole file
//   --segments        one row per contiguous animation run: per-foot state / release reasons, tip clip / float counts + worst, hips min, drop max
//   --tips            tip clip / float episodes per foot
//   --released        released feet by animation and reason, with median hip-to-target vs reach
//   --slide           foot skating: horizontal travel of a planted foot per planted stretch
//   --still           frames where a standing clip plays while the body moves
//   --vertical        does the body bob? root / hips height vs their smooth path, walking only
//   --track <side>    one foot frame by frame (with --from/--to)
//   --snaps           per-frame foot/knee motion by surface + animation, spikes and reversals
//   --misses          corrected feet that ended > 3 cm from their final target (worst 12)
//   --landing         how planted feet sit on the stairs
//   --body            hips above root, pelvis drop, modifiers; every --step frames (default 20)
//   --frame <F>       one frame in full compact form
#include "tool_trace_native.h"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/templates/sort_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>
#include <map>
#include <vector>

using namespace godot;

namespace {

const char *DEFAULT_TRACE = "user://foot_ik_v2.jsonl";
const char *CHECK_TRACE = "user://foot_ik_v2_check.jsonl";
const char *SIDES[2] = { "left", "right" };
// heel grading for --segments (-1.5 cm .. +6 cm is touching)
const double HEEL_CLIP_TOLERANCE = 0.015;
const double HEEL_FLOAT_TOLERANCE = 0.06;
const double STILL_MOVE_SPEED = 0.6;
const int STILL_GRACE_FRAMES = 4;

typedef std::vector<Dictionary> Frames;
typedef std::vector<double> Values;

double num(const Variant &p_value, double p_fallback = NAN) {
	return p_value.get_type() == Variant::FLOAT || p_value.get_type() == Variant::INT ? (double)p_value : p_fallback;
}

// float(x) of the script
double real(const Variant &p_value) {
	return p_value.get_type() == Variant::STRING ? String(p_value).to_float() : (double)p_value;
}

int64_t whole(const Variant &p_value) {
	return (int64_t)real(p_value);
}

String text(const Variant &p_value) {
	return UtilityFunctions::str(p_value);
}

Dictionary dict(const Variant &p_value) {
	return p_value.get_type() == Variant::DICTIONARY ? Dictionary(p_value) : Dictionary();
}

Dictionary sub(const Dictionary &p_dict, const String &p_key) {
	return dict(p_dict.get(p_key, Dictionary()));
}

int64_t frame_of(const Dictionary &p_record) {
	return whole(p_record.get("frame", 0));
}

String anim_of(const Dictionary &p_record) {
	return text(p_record.get("animation", "?")).trim_prefix("moves/");
}

Dictionary foot_of(const Dictionary &p_record, const String &p_side) {
	return sub(sub(p_record, "feet"), p_side);
}

double median(const Values &p_values) {
	if (p_values.empty()) {
		return NAN;
	}
	PackedFloat64Array sorted;
	for (const double v : p_values) {
		sorted.push_back(v);
	}
	sorted.sort();
	return sorted[sorted.size() / 2];
}

double percentile(const Values &p_values, double p_fraction) {
	if (p_values.empty()) {
		return NAN;
	}
	PackedFloat64Array sorted;
	for (const double v : p_values) {
		sorted.push_back(v);
	}
	sorted.sort();
	return sorted[MIN(sorted.size() - 1, (int64_t)(p_fraction * (double)(sorted.size() - 1) + 0.5))];
}

bool is_vector(const Variant &p_value, int p_size) {
	return p_value.get_type() == Variant::ARRAY && Array(p_value).size() >= p_size;
}

String v3(const Variant &p_value) {
	if (is_vector(p_value, 3)) {
		const Array a = p_value;
		return vformat("(%.2f,%.2f,%.2f)", real(a[0]), real(a[1]), real(a[2]));
	}
	return "-";
}

Vector3 delta_of(const Variant &p_a, const Variant &p_b) {
	if (is_vector(p_a, 3) && is_vector(p_b, 3)) {
		const Array a = p_a, b = p_b;
		return Vector3((real_t)(real(b[0]) - real(a[0])), (real_t)(real(b[1]) - real(a[1])), (real_t)(real(b[2]) - real(a[2])));
	}
	return Vector3();
}

double dist(const Variant &p_a, const Variant &p_b) {
	return delta_of(p_a, p_b).length();
}

double rotation_degrees(const Variant &p_a, const Variant &p_b) {
	if (is_vector(p_a, 4) && is_vector(p_b, 4)) {
		const Array a = p_a, b = p_b;
		const Quaternion qa = Quaternion((real_t)real(a[0]), (real_t)real(a[1]), (real_t)real(a[2]), (real_t)real(a[3])).normalized();
		const Quaternion qb = Quaternion((real_t)real(b[0]), (real_t)real(b[1]), (real_t)real(b[2]), (real_t)real(b[3])).normalized();
		// (the engine's angle_to: godot-cpp's own does not clamp and gives NaN for equal rotations)
		return Math::rad_to_deg((double)Variant(qa).call("angle_to", qb));
	}
	return 0.0;
}

double horizontal(const Variant &p_a, const Variant &p_b) {
	const Vector3 d = delta_of(p_a, p_b);
	return Vector2(d.x, d.z).length();
}

String kind_of(const String &p_surface) {
	if (p_surface.begins_with("Stair")) {
		return "stairs";
	}
	if (p_surface.begins_with("Ramp")) {
		return "ramp";
	}
	return !p_surface.is_empty() ? "floor" : "none";
}

Variant joint_of(const Dictionary &p_foot, const String &p_name, const String &p_key) {
	return sub(sub(p_foot, "joints"), p_name).get(p_key, Variant());
}

double root_y(const Dictionary &p_record) {
	const Variant root = p_record.get("root", Variant());
	return root.get_type() == Variant::ARRAY ? real(Array(root)[1]) : 0.0;
}

double hips_y(const Dictionary &p_record) {
	return root_y(p_record) + num(sub(p_record, "body").get("hips_above_root", Variant()), 0.0);
}

// ---- --segments -------------------------------------------------------------------------------------------------------------------------------------------------

String states_text(const std::map<String, int64_t> &p_states) {
	PackedStringArray parts;
	for (const auto &entry : p_states) {
		parts.push_back(vformat("%s:%d", entry.first, entry.second));
	}
	return String(",").join(parts);
}

void print_segment(const Frames &p_frames, size_t p_from, size_t p_to) {
	const Dictionary first = p_frames[p_from];
	const Dictionary last = p_frames[p_to - 1];
	double hips_min = INFINITY, drop_max = 0.0;
	for (size_t i = p_from; i < p_to; i++) {
		const Dictionary body = sub(p_frames[i], "body");
		hips_min = MIN(hips_min, num(body.get("hips_above_root", Variant()), INFINITY));
		drop_max = MAX(drop_max, num(body.get("pelvis_drop", Variant()), 0.0));
	}
	PackedStringArray parts;
	for (const char *side : SIDES) {
		std::map<String, int64_t> states;
		int64_t clip_n = 0, float_n = 0, heel_clip_n = 0, heel_float_n = 0;
		double clip_max = 0.0, float_max = 0.0, heel_clip_max = 0.0, heel_float_max = 0.0;
		for (size_t i = p_from; i < p_to; i++) {
			const Dictionary foot = foot_of(p_frames[i], side);
			String key = text(foot.get("state", "?"));
			if (!text(foot.get("skip_reason", "")).is_empty()) {
				key += String("/") + text(foot["skip_reason"]);
			}
			states[key]++;
			const double clearance = num(foot.get("tip_clearance", Variant()));
			const String event = text(foot.get("tip_event", ""));
			if (event == "TIP_CLIP") {
				clip_n++;
				clip_max = MAX(clip_max, -clearance);
			} else if (event == "TIP_FLOAT") {
				float_n++;
				float_max = MAX(float_max, clearance);
			}
			const double heel = num(foot.get("heel_clearance", Variant()));
			if ((bool)foot.get("grounded", false) && !std::isnan(heel)) {
				if (heel < -HEEL_CLIP_TOLERANCE) {
					heel_clip_n++;
					heel_clip_max = MAX(heel_clip_max, -heel);
				} else if (heel > HEEL_FLOAT_TOLERANCE) {
					heel_float_n++;
					heel_float_max = MAX(heel_float_max, heel);
				}
			}
		}
		parts.push_back(vformat("%s[%s toe clip=%d(%.3f) float=%d(%.3f) | heel clip=%d(%.3f) float=%d(%.3f)]", String(side).substr(0, 1).to_upper(), states_text(states), clip_n, clip_max, float_n,
				float_max, heel_clip_n, heel_clip_max, heel_float_n, heel_float_max));
	}
	UtilityFunctions::print(vformat("f%d-%d %-14s n=%d hips_min=%.2f drop_max=%.3f %s", frame_of(first), frame_of(last), anim_of(first), (int64_t)(p_to - p_from),
			hips_min < INFINITY ? hips_min : -1.0, drop_max, String(" ").join(parts)));
}

void cmd_segments(const Frames &p_frames) {
	UtilityFunctions::print("\nSEGMENTS (contiguous animation runs)");
	size_t start = 0;
	for (size_t i = 1; i <= p_frames.size(); i++) {
		if (i < p_frames.size() && anim_of(p_frames[i]) == anim_of(p_frames[start])) {
			continue;
		}
		print_segment(p_frames, start, i);
		start = i;
	}
}

// ---- --tips -----------------------------------------------------------------------------------------------------------------------------------------------------

struct Episode {
	bool open = false;
	String kind, anim, state;
	int64_t first = 0, last = 0, n = 0;
	double worst = 0.0;
};

void print_episode(const String &p_side, const Episode &p_episode) {
	UtilityFunctions::print(vformat("%-5s %-9s f%d-%d n=%d %-13s worst=%+.3f %s", p_side, p_episode.kind, p_episode.first, p_episode.last, p_episode.n, p_episode.anim, p_episode.worst, p_episode.state));
}

void cmd_tips(const Frames &p_frames) {
	UtilityFunctions::print("\nTIP EPISODES (clip / float, per foot; consecutive frames merged)");
	for (const char *side : SIDES) {
		Episode episode;
		for (const Dictionary &record : p_frames) {
			const Dictionary foot = foot_of(record, side);
			const String kind = text(foot.get("tip_event", ""));
			const int64_t frame = frame_of(record);
			if (!kind.is_empty() && episode.open && episode.kind == kind && frame - episode.last <= 2) {
				episode.last = frame;
				episode.n++;
				const double clearance = num(foot.get("tip_clearance", Variant()), 0.0);
				if (std::abs(clearance) > std::abs(episode.worst)) {
					episode.worst = clearance;
				}
				continue;
			}
			if (episode.open) {
				print_episode(side, episode);
				episode = Episode();
			}
			if (!kind.is_empty()) {
				episode = { true, kind, anim_of(record), vformat("%s/%s", foot.get("state", "?"), foot.get("skip_reason", "")), frame, frame, 1, num(foot.get("tip_clearance", Variant()), 0.0) };
			}
		}
		if (episode.open) {
			print_episode(side, episode);
		}
	}
}

// ---- --released, --misses ---------------------------------------------------------------------------------------------------------------------------------------

void cmd_released(const Frames &p_frames) {
	UtilityFunctions::print("\nRELEASED FEET (animation, side, reason -> frames, median hip_to_target vs reach)");
	struct Group {
		int64_t n = 0;
		Values dist, reach, clearance;
	};
	std::map<String, Group> groups;
	for (const Dictionary &record : p_frames) {
		for (const char *side : SIDES) {
			const Dictionary foot = foot_of(record, side);
			if (text(foot.get("state", "")) != "released") {
				continue;
			}
			Group &group = groups[vformat("%s %s %s", anim_of(record), side, foot.get("skip_reason", "?"))];
			group.n++;
			const Dictionary check = sub(foot, "reach_check");
			if (check.has("hip_to_target")) {
				group.dist.push_back(real(check["hip_to_target"]));
				group.reach.push_back(real(check["reach"]));
			}
			const double clearance = num(foot.get("tip_clearance", Variant()));
			if (!std::isnan(clearance)) {
				group.clearance.push_back(clearance);
			}
		}
	}
	for (const auto &entry : groups) {
		UtilityFunctions::print(vformat("%-40s n=%3d hip_to_target=%.3f reach=%.3f tip_clr_median=%+.3f", entry.first, entry.second.n, median(entry.second.dist), median(entry.second.reach),
				median(entry.second.clearance)));
	}
}

struct Miss {
	double residual;
	int64_t frame;
	String side, anim;
	Variant toe_lift, surface;
};

struct LargestResidual {
	bool operator()(const Miss &a, const Miss &b) const { return a.residual > b.residual; }
};

// Corrected feet that ended more than 3 cm from the target they chased (clamped feet are short of their floor by design).
void cmd_misses(const Frames &p_frames) {
	UtilityFunctions::print("\nMISSES (residual > 0.03 m, not clamped): worst 12");
	std::vector<Miss> rows;
	for (const Dictionary &record : p_frames) {
		for (const char *side : SIDES) {
			const Dictionary foot = foot_of(record, side);
			const Dictionary solve = sub(foot, "reach");
			const double residual = num(solve.get("residual", Variant()), 0.0);
			if (residual > 0.03 && !(bool)solve.get("clamped", false)) {
				rows.push_back({ residual, frame_of(record), side, anim_of(record), foot.get("toe_lift", Variant()), foot.get("surface", Variant()) });
			}
		}
	}
	SortArray<Miss, LargestResidual> sorter;
	if (!rows.empty()) {
		sorter.sort(rows.data(), (int64_t)rows.size());
	}
	UtilityFunctions::print(vformat("%d misses", (int64_t)rows.size()));
	for (size_t i = 0; i < MIN((size_t)12, rows.size()); i++) {
		const Miss &row = rows[i];
		UtilityFunctions::print(vformat("f%d %-5s %-13s residual=%.3f toe_lift=%s surface=%s", row.frame, row.side, row.anim, row.residual, row.toe_lift, row.surface));
	}
}

// ---- --snaps ----------------------------------------------------------------------------------------------------------------------------------------------------

struct Spike {
	double foot_move;
	int64_t frame;
	String side, group;
	double knee_rot, foot_rot;
	Variant state, skip, toe_lift;
};

struct LargestJump {
	bool operator()(const Spike &a, const Spike &b) const { return a.foot_move > b.foot_move; }
};

struct LargestRotation {
	bool operator()(const Spike &a, const Spike &b) const { return MAX(a.knee_rot, a.foot_rot) > MAX(b.knee_rot, b.foot_rot); }
};

// Frame-to-frame leg motion (consecutive physics frames only), split by the surface under the foot, plus the biggest spikes and back-and-forth reversals.
void cmd_snaps(const Frames &p_frames) {
	UtilityFunctions::print("\nSNAPS (per-frame leg motion; frame gap 1 only)");
	struct Group {
		Values foot, knee, knee_rot, foot_rot, hips, drop, jerk;
	};
	std::map<String, Group> groups;
	std::vector<Spike> spikes;
	std::map<String, int64_t> reversals;
	const bool jerk_frames = OS::get_singleton()->get_cmdline_user_args().has("--jerk-frames");
	for (size_t i = 1; i < p_frames.size(); i++) {
		const Dictionary previous = p_frames[i - 1];
		const Dictionary current = p_frames[i];
		if (frame_of(current) - frame_of(previous) != 1) {
			continue;
		}
		// a teleport (the check scene moves the player between surfaces) is not leg motion
		if (dist(previous.get("root", Variant()), current.get("root", Variant())) > 0.2) {
			continue;
		}
		for (const char *side : SIDES) {
			const Dictionary a = foot_of(previous, side);
			const Dictionary b = foot_of(current, side);
			const String key = vformat("%s %s", kind_of(text(b.get("surface", ""))), anim_of(current));
			Group &data = groups[key];
			const double foot_move = dist(a.get("foot_pos", Variant()), b.get("foot_pos", Variant()));
			const double knee_move = dist(joint_of(a, "knee", "position"), joint_of(b, "knee", "position"));
			const double knee_rot = rotation_degrees(joint_of(a, "knee", "rotation_quaternion"), joint_of(b, "knee", "rotation_quaternion"));
			const double foot_rot = rotation_degrees(joint_of(a, "foot", "rotation_quaternion"), joint_of(b, "foot", "rotation_quaternion"));
			data.foot.push_back(foot_move);
			data.knee.push_back(knee_move);
			data.knee_rot.push_back(knee_rot);
			data.foot_rot.push_back(foot_rot);
			// what the IK ADDED this frame: the change of (landed foot - animated ankle)
			const Vector3 correction_a = delta_of(a.get("animated_ankle", Variant()), a.get("foot_pos", Variant()));
			const Vector3 correction_b = delta_of(b.get("animated_ankle", Variant()), b.get("foot_pos", Variant()));
			const double jerk = (correction_b - correction_a).length();
			data.jerk.push_back(jerk);
			if (jerk_frames && jerk > 0.12) {
				UtilityFunctions::print("JERK ", key, " f", current.get("frame", Variant()), " ", side, " ", Math::snapped(jerk, 0.001), " state=", b.get("state", Variant()), " skip=",
						b.get("skip_reason", Variant()), " plant=", b.get("plant", Variant()));
			}
			const Dictionary body_a = sub(previous, "body");
			const Dictionary body_b = sub(current, "body");
			if (String(side) == "left") { // body values are per frame, not per foot
				data.hips.push_back(std::abs(num(body_b.get("hips_above_root", Variant()), 0.0) - num(body_a.get("hips_above_root", Variant()), 0.0)));
				data.drop.push_back(std::abs(num(body_b.get("pelvis_drop", Variant()), 0.0) - num(body_a.get("pelvis_drop", Variant()), 0.0)));
			}
			spikes.push_back({ foot_move, frame_of(current), side, key, knee_rot, foot_rot, b.get("state", Variant()), b.get("skip_reason", Variant()), b.get("toe_lift", Variant()) });
			if (i >= 2) {
				const Vector3 d1 = delta_of(foot_of(p_frames[i - 2], side).get("foot_pos", Variant()), a.get("foot_pos", Variant()));
				const Vector3 d2 = delta_of(a.get("foot_pos", Variant()), b.get("foot_pos", Variant()));
				if (d1.length() > 0.01 && d2.length() > 0.01 && d1.dot(d2) < 0.0) {
					reversals[key]++;
				}
			}
		}
	}
	UtilityFunctions::print(vformat("%-34s %6s  foot m/frame med/p95/max   knee rot deg med/p95/max   reversals  ", "surface animation", "n") +
			String("hips m/frame p95 | pelvis-drop m/frame p95 | IK jerk p95 / max"));
	for (const auto &entry : groups) {
		const Group &data = entry.second;
		if (data.foot.size() < 5) {
			continue;
		}
		UtilityFunctions::print(vformat("%-34s %6d  %.3f / %.3f / %.3f       %5.1f / %5.1f / %5.1f      %d          %.4f | %.4f | %.3f / %.3f", entry.first, (int64_t)data.foot.size(), median(data.foot),
				percentile(data.foot, 0.95), percentile(data.foot, 1.0), median(data.knee_rot), percentile(data.knee_rot, 0.95), percentile(data.knee_rot, 1.0),
				reversals.count(entry.first) ? reversals[entry.first] : (int64_t)0, percentile(data.hips, 0.95), percentile(data.drop, 0.95), percentile(data.jerk, 0.95), percentile(data.jerk, 1.0)));
	}
	SortArray<Spike, LargestJump> by_jump;
	if (!spikes.empty()) {
		by_jump.sort(spikes.data(), (int64_t)spikes.size());
	}
	UtilityFunctions::print("\nBiggest foot jumps (m in one frame):");
	for (size_t i = 0; i < MIN((size_t)10, spikes.size()); i++) {
		const Spike &row = spikes[i];
		UtilityFunctions::print(vformat("f%d %-5s %-30s foot=%.3f knee_rot=%.1f foot_rot=%.1f %s/%s toe_lift=%s", row.frame, row.side, row.group, row.foot_move, row.knee_rot, row.foot_rot, row.state,
				row.skip, row.toe_lift));
	}
	// a leg can flip its joints with the foot hardly moving (twist / knee pops): rank those too
	SortArray<Spike, LargestRotation> by_rotation;
	if (!spikes.empty()) {
		by_rotation.sort(spikes.data(), (int64_t)spikes.size());
	}
	UtilityFunctions::print("\nBiggest joint rotations in one frame (deg), foot barely moved or not:");
	for (size_t i = 0; i < MIN((size_t)6, spikes.size()); i++) {
		const Spike &row = spikes[i];
		UtilityFunctions::print(vformat("f%d %-5s %-30s knee_rot=%.1f foot_rot=%.1f foot=%.3f %s/%s", row.frame, row.side, row.group, row.knee_rot, row.foot_rot, row.foot_move, row.state, row.skip));
	}
}

// ---- --slide, --still -------------------------------------------------------------------------------------------------------------------------------------------

// A planted foot should stay where it landed until the animation lifts it: how far each planted stretch travelled.
void cmd_slide(const Frames &p_frames) {
	UtilityFunctions::print("\nSLIDE (horizontal travel of a planted foot per planted stretch; walking only)");
	struct Group {
		Values slide, length, speed;
	};
	std::map<String, Group> groups;
	for (const char *side : SIDES) {
		Variant start, last;
		int64_t length = 0, previous_frame = -10;
		String kind;
		for (const Dictionary &record : p_frames) {
			const Dictionary foot = foot_of(record, side);
			const bool consecutive = start.get_type() == Variant::NIL || frame_of(record) - previous_frame == 1;
			const bool planted = consecutive && num(foot.get("plant_weight", Variant()), 1.0) >= 0.95 && text(foot.get("state", "")) != "released" && anim_of(record).begins_with("unarmed_walk");
			previous_frame = frame_of(record);
			if (planted) {
				const Variant position = foot.get("foot_pos", Variant());
				if (start.get_type() == Variant::NIL) {
					start = position;
					kind = kind_of(text(foot.get("surface", "")));
				}
				last = position;
				length++;
				continue;
			}
			if (start.get_type() != Variant::NIL && length >= 5) {
				const double slide = horizontal(start, last);
				Group &group = groups[kind];
				group.slide.push_back(slide);
				group.length.push_back((double)length);
				group.speed.push_back(slide / ((double)length / 60.0));
			}
			start = Variant();
			length = 0;
		}
	}
	UtilityFunctions::print(vformat("%-8s %5s  slide m med/p95/max      stretch frames med   speed m/s (slide / time)", "surface", "n"));
	for (const auto &entry : groups) {
		const Group &data = entry.second;
		UtilityFunctions::print(vformat("%-8s %5d  %.3f / %.3f / %.3f     %5.0f                 %.2f (median)", entry.first, (int64_t)data.slide.size(), median(data.slide), percentile(data.slide, 0.95),
				percentile(data.slide, 1.0), median(data.length), median(data.speed)));
	}
}

// If the body moves it must be walking: the root over STILL_MOVE_SPEED while a standing clip plays, longer than the grace frames. One line, the suite greps it.
void cmd_still(const Frames &p_frames) {
	Dictionary counts; // (kept in the order the clips first appear)
	int64_t total = 0, worst = 0, run = 0;
	String run_clip;
	Dictionary previous;
	for (const Dictionary &record : p_frames) {
		const String clip = anim_of(record);
		bool skating = false;
		if (!previous.is_empty() && frame_of(record) == whole(previous.get("frame", -9)) + 1) {
			const Array a = record.get("root", Array());
			const Array b = previous.get("root", Array());
			if (a.size() == 3 && b.size() == 3) {
				const double speed = (double)Vector2((real_t)(real(a[0]) - real(b[0])), (real_t)(real(a[2]) - real(b[2]))).length() * 60.0;
				skating = speed > STILL_MOVE_SPEED && (clip.contains("idle") || clip.contains("land"));
			}
		}
		previous = record;
		if (skating && clip == run_clip) {
			run++;
		} else if (skating) {
			run = 1;
			run_clip = clip;
		} else {
			run = 0;
			run_clip = "";
		}
		if (run > STILL_GRACE_FRAMES) {
			total++;
			counts[clip] = (int64_t)counts.get(clip, 0) + 1;
		}
		worst = MAX(worst, run);
	}
	PackedStringArray parts;
	const Array clips = counts.keys();
	for (int64_t i = 0; i < clips.size(); i++) {
		parts.push_back(vformat("%s:%d", clips[i], counts[clips[i]]));
	}
	UtilityFunctions::print(vformat("STILL_CLIP_MOVING frames=%d worst_run=%d clips=%s", total, worst, !parts.is_empty() ? String(" ").join(parts) : String("-")));
}

// ---- --landing, --vertical --------------------------------------------------------------------------------------------------------------------------------------

// For every planted foot frame on a stair: is the whole sole on one flat tread, or partly supported?
void cmd_landing(const Frames &p_frames) {
	UtilityFunctions::print("\nLANDING (planted feet on stairs)");
	std::map<String, int64_t> counts;
	std::map<String, String> examples;
	for (const Dictionary &record : p_frames) {
		for (const char *side : SIDES) {
			const Dictionary foot = foot_of(record, side);
			if (kind_of(text(foot.get("surface", ""))) != "stairs") {
				continue;
			}
			if (num(foot.get("plant_weight", Variant()), 1.0) < 0.95 || text(foot.get("state", "")) == "released") {
				continue;
			}
			const Variant tip = foot.get("tip_clearance", Variant());
			const Variant heel = foot.get("heel_clearance", Variant());
			const String tip_text = tip.get_type() == Variant::NIL ? "tip_over_edge" : (real(tip) > 0.04 ? "tip_up" : "tip_ok");
			const String heel_text = heel.get_type() == Variant::NIL ? "heel_over_edge" : (real(heel) > 0.04 ? "heel_up" : "heel_ok");
			const String key = vformat("%s + %s", tip_text, heel_text);
			counts[key]++;
			if (key != "tip_ok + heel_ok" && !examples.count(key)) {
				examples[key] = vformat("f%d %s %s", frame_of(record), side, foot.get("surface", Variant()));
			}
		}
	}
	int64_t total = 0;
	for (const auto &entry : counts) {
		total += entry.second;
	}
	for (const auto &entry : counts) {
		UtilityFunctions::print(vformat("%-32s %5d  (%4.1f%%)  %s", entry.first, entry.second, 100.0 * (double)entry.second / (double)MAX(total, (int64_t)1),
				examples.count(entry.first) ? examples[entry.first] : String()));
	}
}

// Does the whole body bob? Root and hips height minus their own moving average (+-10 frames), walking only.
void cmd_vertical(const Frames &p_frames) {
	UtilityFunctions::print("\nVERTICAL (deviation from the smooth path, m; window +-10 frames, walking only)");
	struct Group {
		Values root, hips;
	};
	std::map<String, Group> groups;
	const int64_t half = 10;
	for (int64_t i = half; i < (int64_t)p_frames.size() - half; i++) {
		const Dictionary record = p_frames[i];
		if (!anim_of(record).begins_with("unarmed_walk")) {
			continue;
		}
		if (frame_of(p_frames[i + half]) - frame_of(p_frames[i - half]) != 2 * half) {
			continue;
		}
		double root_mean = 0.0, hips_mean = 0.0;
		for (int64_t j = i - half; j <= i + half; j++) {
			root_mean += root_y(p_frames[j]);
			hips_mean += hips_y(p_frames[j]);
		}
		root_mean /= (double)(2 * half + 1);
		hips_mean /= (double)(2 * half + 1);
		Group &group = groups[vformat("%s %s", kind_of(text(foot_of(record, "left").get("surface", ""))), anim_of(record))];
		group.root.push_back(std::abs(root_y(record) - root_mean));
		group.hips.push_back(std::abs(hips_y(record) - hips_mean));
	}
	UtilityFunctions::print(vformat("%-30s %6s  root dev med/p95/max      hips dev med/p95/max", "surface animation", "n"));
	for (const auto &entry : groups) {
		const Group &data = entry.second;
		if (data.root.size() < 10) {
			continue;
		}
		UtilityFunctions::print(vformat("%-30s %6d  %.3f / %.3f / %.3f      %.3f / %.3f / %.3f", entry.first, (int64_t)data.root.size(), median(data.root), percentile(data.root, 0.95),
				percentile(data.root, 1.0), median(data.hips), percentile(data.hips, 0.95), percentile(data.hips, 1.0)));
	}
}

// ---- --track, --body, --frame -----------------------------------------------------------------------------------------------------------------------------------

void cmd_track(const Frames &p_frames, const String &p_side) {
	UtilityFunctions::print(vformat("\nTRACK %s: frame state foot(x,y,z) d_foot ground_y anim_y plant lift shift surface", p_side));
	Variant previous;
	for (const Dictionary &record : p_frames) {
		const Dictionary foot = foot_of(record, p_side);
		const Variant position = foot.get("foot_pos", Variant());
		const double moved = previous.get_type() == Variant::NIL ? 0.0 : dist(previous, position);
		previous = position;
		const Variant ground = foot.get("ground", Variant());
		const Variant anim = foot.get("animated_ankle", Variant());
		UtilityFunctions::print(vformat("f%d %-22s %s %.3f  g=%.2f a=%.2f p=%.2f lift=%.3f sh=%.2f %s", frame_of(record), vformat("%s/%s", foot.get("state", "?"), foot.get("skip_reason", "")),
				v3(position), moved, ground.get_type() == Variant::ARRAY ? real(Array(ground)[1]) : 0.0, anim.get_type() == Variant::ARRAY ? real(Array(anim)[1]) : 0.0,
				num(foot.get("plant_weight", Variant()), 1.0), num(foot.get("toe_lift", Variant()), 0.0), num(foot.get("stance_shift", Variant()), 0.0), foot.get("surface", Variant())));
	}
}

void cmd_body(const Frames &p_frames, int64_t p_step) {
	UtilityFunctions::print(vformat("\nBODY every %d frames (hips_above_root normal ~0.90)", p_step));
	for (size_t i = 0; i < p_frames.size(); i += p_step) {
		const Dictionary record = p_frames[i];
		const Dictionary body = sub(record, "body");
		const Dictionary modifiers = sub(body, "modifiers_active");
		PackedStringArray on;
		const Array keys = modifiers.keys();
		for (int64_t k = 0; k < keys.size(); k++) {
			if ((bool)modifiers[keys[k]]) {
				on.push_back(String(keys[k]).replace("Modifier", ""));
			}
		}
		UtilityFunctions::print(vformat("f%d %-14s root_y=%.2f hips_y=%.3f hips_above_root=%.2f drop=%.3f lag=%.3f on=%s", frame_of(record), anim_of(record), root_y(record), hips_y(record),
				num(body.get("hips_above_root", Variant()), -1.0), num(body.get("pelvis_drop", Variant()), 0.0), num(body.get("body_lag", Variant()), 0.0), String(",").join(on)));
	}
}

void cmd_frame(const Frames &p_frames, int64_t p_target) {
	Dictionary record = p_frames.back();
	for (const Dictionary &candidate : p_frames) {
		if (whole(candidate.get("frame", -1)) == p_target) {
			record = candidate;
			break;
		}
	}
	UtilityFunctions::print(vformat("\nFRAME %d %s %s yaw=%.1f move_angle=%s root=%s v=%s", frame_of(record), record.get("time", ""), anim_of(record),
			num(record.get("facing_yaw_deg", Variant()), 0.0), record.get("move_angle_deg", Variant()), v3(record.get("root", Variant())), v3(record.get("velocity", Variant()))));
	const Dictionary body = sub(record, "body");
	UtilityFunctions::print(vformat("  v2_enabled=%s pelvis_drop=%.3f hips_above_root=%.2f modifiers=%s", record.get("v2_enabled", Variant()), num(body.get("pelvis_drop", Variant()), 0.0),
			num(body.get("hips_above_root", Variant()), -1.0), body.get("modifiers_active", Variant())));
	for (const char *side : SIDES) {
		const Dictionary foot = foot_of(record, side);
		auto field = [&foot](const char *p_key) { return foot.get(p_key, Variant()); };
		UtilityFunctions::print(vformat("  %-5s %s/%s grounded=%s tip_clr=%s tip_event=%s surface=%s", side, field("state"), field("skip_reason"), field("grounded"), field("tip_clearance"),
				field("tip_event"), field("surface")));
		UtilityFunctions::print(vformat("        foot=%s tip=%s heel=%s heel_clr=%s", v3(field("foot_pos")), v3(field("tip")), v3(field("heel")), field("heel_clearance")));
		UtilityFunctions::print(vformat("        anim_ankle=%s ground=%s reach_check=%s stance_shift=%s toe_lift=%s", v3(field("animated_ankle")), v3(field("ground")), field("reach_check"),
				field("stance_shift"), field("toe_lift")));
		UtilityFunctions::print(vformat("        stance_plan [shift, drop needed]: %s", field("stance_plan")));
		const Dictionary solve = sub(foot, "reach");
		UtilityFunctions::print(vformat("        solve: needed=%s reach=%s residual=%s target_local=%s solved=%s landed=%s", solve.get("needed", Variant()), solve.get("reach", Variant()),
				solve.get("residual", Variant()), v3(solve.get("target_local", Variant())), v3(solve.get("solved_ankle", Variant())), v3(solve.get("landed", Variant()))));
	}
}

Frames load_frames(const String &p_path, int64_t p_from, int64_t p_to) {
	const String real_path = p_path.begins_with("user://") ? ProjectSettings::get_singleton()->globalize_path(p_path) : p_path;
	const Ref<FileAccess> file = FileAccess::open(real_path, FileAccess::READ);
	Frames out;
	if (file.is_null()) {
		return out;
	}
	Ref<JSON> parser;
	parser.instantiate();
	while (!file->eof_reached()) {
		const String line = file->get_line().strip_edges();
		if (line.is_empty() || parser->parse(line) != OK || parser->get_data().get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary record = parser->get_data();
		const int64_t frame = frame_of(record);
		if ((p_from >= 0 && frame < p_from) || (p_to >= 0 && frame > p_to)) {
			continue;
		}
		out.push_back(record);
	}
	return out;
}

} // namespace

void ToolAnalyzeV2Trace::_ready() {
	String trace = DEFAULT_TRACE, track;
	int64_t from = -1, to = -1, step = 20, target = -1;
	Dictionary modes;
	const PackedStringArray raw = OS::get_singleton()->get_cmdline_user_args();
	for (int i = 0; i < raw.size(); i++) {
		const String arg = raw[i];
		auto value = [&raw, &i](const String &p_missing) {
			i++;
			return i < raw.size() ? raw[i] : p_missing;
		};
		if (arg == "--trace") {
			trace = value(DEFAULT_TRACE);
		} else if (arg == "--check") {
			trace = CHECK_TRACE;
		} else if (arg == "--from") {
			from = value("-1").to_int();
		} else if (arg == "--to") {
			to = value("-1").to_int();
		} else if (arg == "--frame") {
			target = value("-1").to_int();
			modes["frame"] = true;
		} else if (arg == "--track") {
			track = value("left");
			modes["track"] = true;
		} else if (arg == "--step") {
			step = MAX((int64_t)1, value("20").to_int());
		} else if (arg == "--segments" || arg == "--tips" || arg == "--released" || arg == "--body" || arg == "--misses" || arg == "--snaps" || arg == "--vertical" || arg == "--slide" ||
				arg == "--landing" || arg == "--still") {
			modes[arg.trim_prefix("--")] = true;
		}
	}
	const Frames frames = load_frames(trace, from, to);
	if (frames.empty()) {
		UtilityFunctions::print("No frames in ", trace);
		get_tree()->quit(1);
		return;
	}
	UtilityFunctions::print(vformat("%d frames, %s .. %s, mode=%s, physics frames %d..%d", (int64_t)frames.size(), frames.front().get("time", "?"), frames.back().get("time", "?"),
			frames.front().get("mode", "?"), frame_of(frames.front()), frame_of(frames.back())));
	bool ran = false;
	auto wanted = [&modes, &ran](const char *p_mode) {
		const bool on = modes.has(p_mode);
		ran = ran || on;
		return on;
	};
	if (wanted("frame")) {
		cmd_frame(frames, target);
	}
	if (wanted("segments")) {
		cmd_segments(frames);
	}
	if (wanted("tips")) {
		cmd_tips(frames);
	}
	if (wanted("released")) {
		cmd_released(frames);
	}
	if (wanted("misses")) {
		cmd_misses(frames);
	}
	if (wanted("snaps")) {
		cmd_snaps(frames);
	}
	if (wanted("landing")) {
		cmd_landing(frames);
	}
	if (wanted("slide")) {
		cmd_slide(frames);
	}
	if (wanted("still")) {
		cmd_still(frames);
	}
	if (wanted("vertical")) {
		cmd_vertical(frames);
	}
	if (wanted("track")) {
		cmd_track(frames, track);
	}
	if (wanted("body")) {
		cmd_body(frames, step);
	}
	if (!ran) {
		UtilityFunctions::print("No mode. Use --segments, --tips, --released, --body or --frame N.");
	}
	get_tree()->quit(0);
}

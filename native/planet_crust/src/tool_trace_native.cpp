// ToolAnalyzeTrace, ToolAnalyzeJointTrace and ToolParseAll.
#include "tool_trace_native.h"

#include <godot_cpp/classes/class_db_singleton.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/templates/sort_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>
#include <vector>

using namespace godot;

namespace {

const char *DEFAULT_TRACE = "user://foot_ik_controlled.jsonl";
const double FOOT_ZONE_MIN_LATERAL = 0.06;
const double FOOT_ZONE_MAX_LATERAL = 0.56;
const double FOOT_ZONE_MAX_LONGITUDINAL = 0.40;

String utf(const char *p_text) {
	return String::utf8(p_text);
}

String text(const Variant &p_value) {
	return UtilityFunctions::str(p_value);
}

double num(const Variant &p_value) {
	return p_value.get_type() == Variant::STRING ? String(p_value).to_float() : (double)p_value;
}

int64_t whole(const Variant &p_value) {
	return p_value.get_type() == Variant::STRING ? String(p_value).to_int() : (int64_t)(double)p_value;
}

Dictionary dict(const Variant &p_value) {
	return p_value.get_type() == Variant::DICTIONARY ? Dictionary(p_value) : Dictionary();
}

Dictionary sub(const Dictionary &p_dict, const String &p_key) {
	return dict(p_dict.get(p_key, Dictionary()));
}

Vector3 parse_vec3(const String &p_text) {
	const PackedStringArray parts = p_text.replace("(", "").replace(")", "").strip_edges().split(",");
	if (parts.size() < 3) {
		return Vector3();
	}
	return Vector3((real_t)parts[0].to_float(), (real_t)parts[1].to_float(), (real_t)parts[2].to_float());
}

Vector3 field_vec3(const Dictionary &p_dict, const String &p_key) {
	return parse_vec3(text(p_dict.get(p_key, "(0,0,0)")));
}

String anim_name(const Dictionary &p_frame) {
	return text(p_frame.get("animation", "?")).get_file();
}

double flat_speed(const Vector3 &p_velocity) {
	return Vector2(p_velocity.x, p_velocity.z).length();
}

// ---- joint traces -----------------------------------------------------------------------------------------------------------------------------------------------

const double MARGIN = 1.5;
const double FLOOR_DEG = 4.0;
const double FLOOR_CM = 4.0;
const double QUIET = 0.5;

struct Run {
	String name;
	std::vector<int64_t> frames;
	std::vector<Dictionary> joints;
};

struct Snap {
	String run, bone, kind;
	int64_t frame = 0;
	double value = 0.0, others = 0.0, ratio = 0.0;
};

struct WorstFirst {
	bool operator()(const Snap &a, const Snap &b) const { return a.ratio > b.ratio; }
};

double turn_between(const Array &p_a, const Array &p_b) {
	const double dot = std::abs(num(p_a[3]) * num(p_b[3]) + num(p_a[4]) * num(p_b[4]) + num(p_a[5]) * num(p_b[5]) + num(p_a[6]) * num(p_b[6]));
	return Math::rad_to_deg(2.0 * std::acos(CLAMP(dot, 0.0, 1.0)));
}

Vector3 position_of(const Array &p_pose) {
	return Vector3((real_t)num(p_pose[0]), (real_t)num(p_pose[1]), (real_t)num(p_pose[2]));
}

void analyze_run(const Run &p_run, const String &p_only, std::vector<Snap> &r_found) {
	const size_t count = p_run.joints.size();
	if (count < 4) {
		return;
	}
	const Array bones = p_run.joints[0].keys();
	for (int64_t b = 0; b < bones.size(); b++) {
		const String bone = bones[b];
		if (!p_only.is_empty() && bone != p_only) {
			continue;
		}
		std::vector<double> turns, moves;
		for (size_t k = 1; k < count; k++) {
			const Array a = p_run.joints[k - 1].get(bone, Array());
			const Array c = p_run.joints[k].get(bone, Array());
			if (a.is_empty() || c.is_empty()) {
				turns.push_back(0.0);
				moves.push_back(0.0);
				continue;
			}
			turns.push_back(turn_between(a, c));
			moves.push_back((double)position_of(a).distance_to(position_of(c)) * 100.0);
		}
		if (p_run.name.find("run") != 0 && count > 8) { // a clip: its end pose against its start (the loop seam when it loops)
			const Array end = p_run.joints[count - 1].get(bone, Array());
			const Array start = p_run.joints[0].get(bone, Array());
			if (!end.is_empty() && !start.is_empty()) {
				const double seam = turn_between(end, start);
				double typical = 0.0;
				for (const double v : turns) {
					typical = MAX(typical, v);
				}
				if (seam > 6.0 && seam > MARGIN * MAX(typical, 0.5)) {
					r_found.push_back({ p_run.name + String(" (seam)"), bone, "turn", 0, seam, typical, seam / MAX(typical, 0.001) });
				}
			}
		}
		for (int pass = 0; pass < 2; pass++) {
			const std::vector<double> &values = pass == 0 ? turns : moves;
			const double floor_value = pass == 0 ? FLOOR_DEG : FLOOR_CM;
			double first = 0.0, second = 0.0;
			for (const double v : values) {
				if (v > first) {
					second = first;
					first = v;
				} else if (v > second) {
					second = v;
				}
			}
			for (size_t k = 0; k < values.size(); k++) {
				const double others = values[k] == first ? second : first;
				if (values[k] > floor_value && values[k] > MARGIN * others) {
					const double before = k > 0 ? values[k - 1] : 0.0;
					const double after = k + 1 < values.size() ? values[k + 1] : 0.0;
					if (before < QUIET * values[k] && after < QUIET * values[k]) {
						r_found.push_back({ p_run.name, bone, pass == 0 ? "turn" : "move", p_run.frames[k + 1], values[k], others, values[k] / MAX(others, 0.001) });
					}
				}
			}
		}
	}
}

} // namespace

void ToolAnalyzeJointTrace::_ready() {
	String path = "user://skeleton_joints.jsonl", only;
	int64_t top = 25, from = -1, to = -1;
	const PackedStringArray raw = OS::get_singleton()->get_cmdline_user_args();
	for (int i = 0; i < raw.size(); i++) {
		const String arg = raw[i];
		if ((arg == "--trace" || arg == "--top" || arg == "--bone" || arg == "--frames") && i + 1 < raw.size()) {
			const String value = raw[++i];
			if (arg == "--trace") {
				path = value;
			} else if (arg == "--top") {
				top = value.to_int();
			} else if (arg == "--bone") {
				only = value;
			} else {
				from = value.get_slice("-", 0).to_int();
				to = value.get_slice("-", 1).to_int();
			}
		}
	}
	const Ref<FileAccess> file = FileAccess::open(path, FileAccess::READ);
	if (file.is_null()) {
		UtilityFunctions::print("cannot open ", path);
		get_tree()->quit(1);
		return;
	}
	std::vector<Run> runs; // each: a clip, or a stretch of consecutive frames
	int64_t last_frame = -9999;
	String last_clip = String::chr(1);
	while (!file->eof_reached()) {
		const String line = file->get_line();
		if (line.is_empty()) {
			continue;
		}
		const Dictionary row = dict(JSON::parse_string(line));
		const int64_t frame = whole(row["frame"]);
		const String clip = text(row.get("clip", ""));
		if (from >= 0 && (frame < from || frame > to)) {
			continue;
		}
		if (clip != last_clip || frame != last_frame + 1) {
			runs.push_back({ !clip.is_empty() ? clip : vformat("run%d", (int64_t)runs.size()), {}, {} });
		}
		last_clip = clip;
		last_frame = frame;
		runs.back().frames.push_back(frame);
		runs.back().joints.push_back(dict(row["joints"]));
	}
	std::vector<Snap> found;
	int64_t total = 0;
	for (const Run &run : runs) {
		total += run.frames.size();
		analyze_run(run, only, found);
	}
	SortArray<Snap, WorstFirst> sorter;
	if (!found.empty()) {
		sorter.sort(found.data(), (int64_t)found.size());
	}
	UtilityFunctions::print(vformat("%d runs, %d frames, %d snaps (spikes with quiet neighbours)", (int64_t)runs.size(), total, (int64_t)found.size()));
	for (int64_t k = 0; k < MIN(top, (int64_t)found.size()); k++) {
		const Snap &f = found[k];
		UtilityFunctions::print(
				vformat("  %-26s f%-6d %-26s %-5s %7.1f %s (rest of run %.1f, ratio %.1f)", f.run, f.frame, f.bone, f.kind, f.value, f.kind == "turn" ? "deg" : "cm", f.others, f.ratio));
	}
	get_tree()->quit();
}

// ---- foot_ik traces ---------------------------------------------------------------------------------------------------------------------------------------------

void ToolAnalyzeTrace::println(const String &p_line) {
	printed_chars += p_line.length() + 1;
	UtilityFunctions::print(p_line);
}

void ToolAnalyzeTrace::token_footer() {
	const int64_t tokens = (int64_t)std::ceil((double)printed_chars / 4.0);
	UtilityFunctions::print("");
	UtilityFunctions::print(vformat(utf("── output stats: %d chars | ~%d tokens ──"), printed_chars, tokens));
}

Array ToolAnalyzeTrace::load_frames(const String &p_path, int64_t p_last_n, const String &p_anim, int64_t p_step, bool p_changes_only) {
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		UtilityFunctions::push_error(String("Cannot open trace: ") + p_path);
		return Array();
	}
	Array frames;
	Ref<JSON> parser;
	parser.instantiate();
	while (!file->eof_reached()) {
		const String line = file->get_line().strip_edges();
		if (line.is_empty() || parser->parse(line) != OK) {
			continue;
		}
		const Variant parsed = parser->get_data();
		if (parsed.get_type() != Variant::NIL) {
			frames.append(parsed);
		}
	}
	file->close();
	if (!p_anim.is_empty()) {
		Array kept;
		for (int64_t i = 0; i < frames.size(); i++) {
			if (text(dict(frames[i]).get("animation", "")).contains(p_anim)) {
				kept.append(frames[i]);
			}
		}
		frames = Array(kept);
	}
	if (p_last_n > 0 && frames.size() > p_last_n) {
		frames = frames.slice(frames.size() - p_last_n);
	}
	if (p_changes_only && !frames.is_empty()) {
		Array filtered;
		String last_anim, last_on_floor;
		double last_left = -1.0, last_right = -1.0;
		for (int64_t i = 0; i < frames.size(); i++) {
			const Dictionary frame = dict(frames[i]);
			const String anim = text(frame.get("animation", ""));
			const String on_floor = text(frame.get("on_floor", ""));
			const Dictionary feet = sub(frame, "feet");
			const double left = num(sub(feet, "left").get("ground_weight", 0.0));
			const double right = num(sub(feet, "right").get("ground_weight", 0.0));
			const bool changed = anim != last_anim || on_floor != last_on_floor || std::abs(left - last_left) > 0.15 || std::abs(right - last_right) > 0.15;
			if (changed || filtered.is_empty()) {
				filtered.append(frames[i]);
				last_anim = anim;
				last_on_floor = on_floor;
				last_left = left;
				last_right = right;
			}
		}
		frames = Array(filtered);
	}
	if (p_step > 1 && !frames.is_empty()) {
		Array stepped;
		for (int64_t i = 0; i < frames.size(); i += p_step) {
			stepped.append(frames[i]);
		}
		frames = Array(stepped);
	}
	return frames;
}

void ToolAnalyzeTrace::cmd_summary(const Array &p_frames) {
	Dictionary buckets;
	for (int64_t i = 0; i < p_frames.size(); i++) {
		const Dictionary frame = dict(p_frames[i]);
		const String anim = anim_name(frame);
		PackedFloat64Array speeds = buckets.get(anim, PackedFloat64Array());
		speeds.push_back(flat_speed(field_vec3(frame, "velocity")));
		buckets[anim] = speeds;
	}
	println(vformat("%-30s %6s  %8s  %8s", "Animation", "Frames", "AvgSpd", "MaxSpd"));
	println(String("-").repeat(58));
	Array names = buckets.keys();
	names.sort();
	for (int64_t n = 0; n < names.size(); n++) {
		const PackedFloat64Array speeds = buckets[names[n]];
		double sum = 0.0, maximum = 0.0;
		for (int64_t i = 0; i < speeds.size(); i++) {
			sum += speeds[i];
			maximum = MAX(maximum, speeds[i]);
		}
		println(vformat("%-30s %6d  %8.3f  %8.3f", names[n], speeds.size(), sum / speeds.size(), maximum));
	}
}

void ToolAnalyzeTrace::cmd_arrows(const Array &p_frames) {
	println(vformat("%5s  %-28s  %7s  %7s  %7s", "Fr", "Animation", utf("Blue°"), utf("Red°(rel)"), utf("Δ°")));
	println(String("-").repeat(62));
	for (int64_t i = 0; i < p_frames.size(); i++) {
		const Dictionary frame = dict(p_frames[i]);
		const Vector3 velocity = field_vec3(frame, "velocity");
		if (flat_speed(velocity) < 0.3) {
			continue;
		}
		const double blue = Math::rad_to_deg(std::atan2((double)velocity.x, (double)-velocity.z));
		const double blue_relative = blue - num(frame.get("root_yaw_deg", 0.0));
		const double red_relative = field_vec3(sub(sub(frame, "bones"), "Spine2"), "root_relative_rotation_deg").y;
		const double delta = std::fmod(blue_relative - red_relative + 180.0, 360.0) - 180.0;
		println(vformat("%5d  %-28s  %+7.1f  %+7.1f  %+7.1f", frame.get("frame", 0), anim_name(frame), blue_relative, red_relative, delta));
	}
}

void ToolAnalyzeTrace::cmd_feet(const Array &p_frames) {
	println(vformat("%5s  %-22s  %5s  %7s  %7s  %5s  %7s  %7s  %8s", "Fr", "Animation", "Lw", "L_tgt", "L_sol", "Rw", "R_tgt", "R_sol", "on_floor"));
	println(String("-").repeat(88));
	for (int64_t i = 0; i < p_frames.size(); i++) {
		const Dictionary frame = dict(p_frames[i]);
		const Dictionary feet = sub(frame, "feet");
		const Dictionary left = sub(feet, "left");
		const Dictionary right = sub(feet, "right");
		println(vformat("%5d  %-22s  %5.2f  %7.3f  %7.3f  %5.2f  %7.3f  %7.3f  %8s", frame.get("frame", 0), anim_name(frame), num(left.get("ground_weight", 0.0)),
				(double)field_vec3(left, "smoothed_target").y, (double)field_vec3(left, "solved_foot_pos").y, num(right.get("ground_weight", 0.0)),
				(double)field_vec3(right, "smoothed_target").y, (double)field_vec3(right, "solved_foot_pos").y, text(frame.get("on_floor", "?"))));
	}
}

void ToolAnalyzeTrace::cmd_diff(const Array &p_frames) {
	println(vformat("%5s  %-22s  %10s  %10s  %10s  %10s  %10s", "Fr", "Animation", "L_rot_diff", "L_pos_diff", "R_rot_diff", "R_pos_diff", "Status"));
	println(String("-").repeat(86));
	for (int64_t i = 0; i < p_frames.size(); i++) {
		const Dictionary frame = dict(p_frames[i]);
		const Dictionary feet = sub(frame, "feet");
		const Dictionary left = sub(feet, "left");
		const Dictionary right = sub(feet, "right");
		const double left_rotation = num(left.get("diff_rot_deg", 0.0));
		const double left_position = num(left.get("diff_pos_m", 0.0)) * 1000.0;
		const double right_rotation = num(right.get("diff_rot_deg", 0.0));
		const double right_position = num(right.get("diff_pos_m", 0.0)) * 1000.0;
		const double most = MAX(left_rotation, right_rotation);
		const String status = most < 0.5 ? utf("✓ SYNCED") : (most < 20.0 ? String("ADAPTED") : utf("⚠ DIFF"));
		println(vformat(utf("%5d  %-22s  %9.1f°  %8.1fmm  %9.1f°  %8.1fmm  %10s"), whole(frame.get("frame", 0)), anim_name(frame), left_rotation, left_position, right_rotation,
				right_position, status));
	}
}

void ToolAnalyzeTrace::cmd_bones(const Array &p_frames, const PackedStringArray &p_bones) {
	String header = vformat("%5s  %-22s", "Fr", "Anim");
	for (int b = 0; b < p_bones.size(); b++) {
		header += vformat("  %8s  %8s  %8s", p_bones[b] + String(" rx"), p_bones[b] + String(" ry"), p_bones[b] + String(" rz"));
	}
	println(header);
	println(String("-").repeat(30 + 28 * p_bones.size()));
	for (int64_t i = 0; i < p_frames.size(); i++) {
		const Dictionary frame = dict(p_frames[i]);
		String row = vformat("%5d  %-22s", frame.get("frame", 0), anim_name(frame));
		const Dictionary bones = sub(frame, "bones");
		for (int b = 0; b < p_bones.size(); b++) {
			const Vector3 rotation = field_vec3(sub(bones, p_bones[b]), "rotation_deg");
			row += vformat("  %8.2f  %8.2f  %8.2f", (double)rotation.x, (double)rotation.y, (double)rotation.z);
		}
		println(row);
	}
}

void ToolAnalyzeTrace::cmd_anomalies(const Array &p_frames) {
	println(vformat("%12s  %-20s  %-18s  %s", "Frames", "Animation", "Anomaly Type", "Details"));
	println(String("-").repeat(78));
	struct Event {
		int64_t start = 0, end = 0, count = 0;
		String anim, type, detail;
	};
	std::vector<Event> events;
	Event current;
	for (int64_t i = 0; i < p_frames.size(); i++) {
		const Dictionary frame = dict(p_frames[i]);
		const int64_t number = whole(frame.get("frame", 0));
		const String anim = anim_name(frame);
		const bool on_floor = text(frame.get("on_floor", "false")) == "true";
		const Dictionary feet = sub(frame, "feet");
		const Dictionary left = sub(feet, "left");
		const Dictionary right = sub(feet, "right");
		const double left_weight = num(left.get("ground_weight", 0.0));
		const double right_weight = num(right.get("ground_weight", 0.0));
		const double speed = flat_speed(field_vec3(frame, "velocity"));
		String type, detail;
		const Vector3 root = field_vec3(frame, "root");
		Vector3 left_direction = field_vec3(left, "hip_pos") - field_vec3(right, "hip_pos");
		left_direction.y = 0.0;
		// the stance rectangle follows the body's yaw; older captures without it keep the hip axis
		if (frame.has("root_yaw_deg")) {
			const double yaw = Math::deg_to_rad(num(frame["root_yaw_deg"]));
			left_direction = Vector3((real_t)-std::cos(yaw), 0.0, (real_t)std::sin(yaw));
		}
		if (left_direction.length_squared() > (real_t)0.0001) {
			left_direction = left_direction.normalized();
			const Vector3 forward = Vector3(0, 1, 0).cross(left_direction).normalized();
			for (const char *side : { "left", "right" }) {
				const Vector3 from_root = field_vec3(sub(feet, side), "solved_foot_pos") - root;
				const double lateral = (double)from_root.dot(left_direction) * (String(side) == "left" ? 1.0 : -1.0);
				const double longitudinal = from_root.dot(forward);
				if (lateral < FOOT_ZONE_MIN_LATERAL || lateral > FOOT_ZONE_MAX_LATERAL || std::abs(longitudinal) > FOOT_ZONE_MAX_LONGITUDINAL) {
					type = "FOOT_SAFE_ZONE";
					detail = vformat("%s lat=%.3f long=%.3f", side, lateral, longitudinal);
					break;
				}
			}
		}
		if (type.is_empty() && on_floor && speed < 0.1 && (left_weight < 0.5 || right_weight < 0.5)) {
			type = "IDLE_WEIGHT_DIP";
			detail = vformat("Lw=%.2f Rw=%.2f", left_weight, right_weight);
		} else if (type.is_empty()) {
			const double left_gap = field_vec3(left, "smoothed_target").distance_to(field_vec3(left, "solved_foot_pos"));
			const double right_gap = field_vec3(right, "smoothed_target").distance_to(field_vec3(right, "solved_foot_pos"));
			if ((left_weight > 0.8 && left_gap > 0.12) || (right_weight > 0.8 && right_gap > 0.12)) {
				type = "IK_DIVERGENCE";
				detail = vformat("L_gap=%.3fm R_gap=%.3fm", left_gap, right_gap);
			}
		}
		if (type.is_empty()) {
			if (current.count > 0) {
				events.push_back(current);
				current = Event();
			}
		} else if (current.count == 0 || current.type != type || current.anim != anim) {
			if (current.count > 0) {
				events.push_back(current);
			}
			current = { number, number, 1, anim, type, detail };
		} else {
			current.end = number;
			current.count++;
			current.detail = detail;
		}
	}
	if (current.count > 0) {
		events.push_back(current);
	}
	if (events.empty()) {
		println(vformat("No anomalies detected across %d frames.", p_frames.size()));
		return;
	}
	for (const Event &event : events) {
		const String range = event.count == 1 ? vformat("%d", event.start) : vformat("%d..%d", event.start, event.end);
		println(vformat("%12s  %-20s  %-18s  %s (%d frames)", range, event.anim, event.type, event.detail, event.count));
	}
}

void ToolAnalyzeTrace::cmd_inspect(const Array &p_frames, int64_t p_target) {
	if (p_frames.is_empty()) {
		return;
	}
	Variant frame = p_frames[p_frames.size() - 1];
	if (p_target >= 0) {
		for (int64_t i = 0; i < p_frames.size(); i++) {
			if (whole(dict(p_frames[i]).get("frame", -1)) == p_target) {
				frame = p_frames[i];
				break;
			}
		}
	}
	println(JSON::stringify(frame, "  "));
}

void ToolAnalyzeTrace::_ready() {
	String trace = DEFAULT_TRACE, anim;
	int64_t last_n = 40, step = 1, frame_number = -1;
	bool changes_only = false, summary = false, anomalies = false, arrows = false, feet = false, diff = false, inspect = false, has_frame = false;
	PackedStringArray bones;
	const PackedStringArray raw = OS::get_singleton()->get_cmdline_user_args();
	for (int i = 0; i < raw.size(); i++) {
		const String token = raw[i];
		const bool has_value = i + 1 < raw.size();
		if (token == "--trace" && has_value) {
			trace = raw[++i];
		} else if (token == "--last-n" && has_value) {
			last_n = raw[++i].to_int();
		} else if (token == "--step" && has_value) {
			step = MAX((int64_t)1, raw[++i].to_int());
		} else if (token == "--changes-only") {
			changes_only = true;
		} else if (token == "--anim" && has_value) {
			anim = raw[++i];
		} else if (token == "--summary") {
			summary = true;
		} else if (token == "--diff") {
			diff = true;
		} else if (token == "--anomalies") {
			anomalies = true;
		} else if (token == "--arrows") {
			arrows = true;
		} else if (token == "--inspect") {
			inspect = true;
		} else if (token == "--frame" && has_value) {
			frame_number = raw[++i].to_int();
			has_frame = true;
		} else if (token == "--feet") {
			feet = true;
		} else if (token == "--bones") {
			while (i + 1 < raw.size() && !raw[i + 1].begins_with("-")) {
				bones.push_back(raw[++i]);
			}
		}
	}
	const String path = trace.begins_with("user://") ? ProjectSettings::get_singleton()->globalize_path(trace) : trace;
	const Array frames = load_frames(path, last_n, anim, step, changes_only);
	if (frames.is_empty()) {
		println(String("No matching frames found in: ") + path);
		token_footer();
		get_tree()->quit(1);
		return;
	}
	bool ran = false;
	if (inspect || has_frame) {
		cmd_inspect(frames, frame_number);
		ran = true;
	}
	if (summary) {
		cmd_summary(frames);
		ran = true;
	}
	if (diff) {
		cmd_diff(frames);
		ran = true;
	}
	if (anomalies) {
		cmd_anomalies(frames);
		ran = true;
	}
	if (arrows) {
		cmd_arrows(frames);
		ran = true;
	}
	if (feet) {
		cmd_feet(frames);
		ran = true;
	}
	if (!bones.is_empty()) {
		cmd_bones(frames, bones);
		ran = true;
	}
	if (!ran) {
		println(utf("No mode selected. Use --inspect, --summary, --diff, --anomalies, --arrows, --feet, or --bones BONE…"));
	}
	token_footer();
	get_tree()->quit(0);
}

// ---- parse check ------------------------------------------------------------------------------------------------------------------------------------------------

void ToolParseAll::scan(const String &p_dir, PackedStringArray &r_bad) {
	const PackedStringArray files = DirAccess::get_files_at(p_dir);
	for (int64_t i = 0; i < files.size(); i++) {
		if (!files[i].ends_with(".gd")) {
			continue;
		}
		const String path = p_dir.path_join(files[i]);
		// The voxel generator extends a class only the voxel engine build has.
		if (files[i] == "real_planet_generator.gd" && !ClassDBSingleton::get_singleton()->class_exists("VoxelGeneratorScript")) {
			continue;
		}
		// load() hands back a script that failed to compile too; only can_instantiate() tells.
		const Ref<Script> script = ResourceLoader::get_singleton()->load(path);
		if (script.is_null() || (!script->can_instantiate() && !script->is_abstract())) {
			r_bad.push_back(path);
		}
	}
	const PackedStringArray folders = DirAccess::get_directories_at(p_dir);
	for (int64_t i = 0; i < folders.size(); i++) {
		if (!folders[i].begins_with(".") && folders[i] != "addons" && folders[i] != ".venv") {
			scan(p_dir.path_join(folders[i]), r_bad);
		}
	}
}

void ToolParseAll::_ready() {
	PackedStringArray bad;
	scan("res://", bad);
	for (int64_t i = 0; i < bad.size(); i++) {
		UtilityFunctions::print("PARSEFAIL ", bad[i]);
	}
	UtilityFunctions::print("PARSE_ALL bad=", bad.size());
	get_tree()->quit(bad.size() > 0 ? 1 : 0);
}

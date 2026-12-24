#include "lab_joint_recorder_native.h"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;

namespace {
constexpr size_t WINDOW = 120;
constexpr double MARGIN = 1.5;
constexpr double FLOOR_DEG = 4.0;
constexpr double FLOOR_METERS = 0.04;
constexpr size_t WARMUP_FRAMES = 30;
constexpr double TELEPORT_METERS = 0.5; // the whole skeleton moving farther than this in a frame (the checks place the player) restarts the history
constexpr double CONTINUES = 0.5; // the next frame's motion at least this share of the candidate's: it goes on, it is a fast motion not a snap
constexpr size_t BODY_WIDE = 8;
constexpr const char *TRACE_PATH = "user://skeleton_joints.jsonl";

double turn_between(const Quaternion &p_a, const Quaternion &p_b) {
	return Math::rad_to_deg(2.0 * Math::acos(CLAMP(Math::abs((double)p_a.dot(p_b)), 0.0, 1.0)));
}
} // namespace

LabJointRecorder *LabJointRecorder::from_arguments(Node *p_parent, const PackedStringArray &p_args, Skeleton3D *p_skeleton, const String &p_label, AnimationPlayer *p_anim_player) {
	const bool trace = p_args.has("--joint-log=trace");
	if (!trace && !p_args.has("--joint-log")) {
		return nullptr;
	}
	LabJointRecorder *recorder = memnew(LabJointRecorder)->setup(p_skeleton, p_label, trace, p_anim_player);
	p_parent->add_child(recorder);
	return recorder;
}

LabJointRecorder *LabJointRecorder::setup(Skeleton3D *p_skeleton, const String &p_label, bool p_trace, AnimationPlayer *p_anim_player) {
	skeleton = p_skeleton;
	anim_player = p_anim_player;
	label = p_label;
	joints.resize(skeleton->get_bone_count());
	for (int b = 0; b < (int)joints.size(); b++) {
		joints[b].name = skeleton->get_bone_name(b);
		joints[b].parent = skeleton->get_bone_parent(b);
	}
	if (p_trace) {
		trace_file = FileAccess::open(TRACE_PATH, FileAccess::WRITE);
	}
	skeleton->connect("skeleton_updated", callable_mp(this, &LabJointRecorder::on_updated));
	return this;
}

String LabJointRecorder::head(int64_t p_frame) const {
	return vformat("[JointLog]%s f%d ", label.is_empty() ? String() : " " + label, p_frame);
}

void LabJointRecorder::on_updated() {
	const int64_t frame = Engine::get_singleton()->get_process_frames();
	if (anim_player != nullptr && StringName(anim_player->get_current_animation()) != last_clip) { // (a snap near a change of clip is read against that)
		last_clip = anim_player->get_current_animation();
		mark("clip " + String(last_clip));
	}
	if (frame == last_frame) {
		return; // (a second publish in the same frame: the same pose)
	}
	last_frame = frame;
	const int count = (int)joints.size();
	std::vector<Transform3D> globals(count);
	std::vector<Quaternion> turned(count);
	for (int b = 0; b < count; b++) {
		globals[b] = skeleton->get_bone_global_pose(b);
	}
	for (int b = 0; b < count; b++) {
		const Basis parent = joints[b].parent >= 0 ? globals[joints[b].parent].basis.orthonormalized() : Basis();
		turned[b] = (parent.inverse() * globals[b].basis.orthonormalized()).get_rotation_quaternion();
	}
	const Vector3 origin = skeleton->get_global_position();
	if (have_last && origin.distance_to(last_origin) > TELEPORT_METERS) {
		have_last = false;
		for (Joint &joint : joints) {
			joint.turns.clear();
			joint.moves.clear();
		}
	}
	last_origin = origin;
	if (have_last) {
		std::vector<double> turns(count), moves(count);
		for (int b = 0; b < count; b++) {
			turns[b] = turn_between(joints[b].last_turn, turned[b]);
			moves[b] = joints[b].last_place.distance_to(globals[b].origin);
		}
		for (const Candidate &one : pending) { // the candidates of the frame before, now that this frame's motion is known
			const double next = one.turn ? turns[one.bone] : moves[one.bone] * 100.0;
			if (next >= CONTINUES * one.value) {
				fast_count++;
			} else {
				snap(one);
			}
		}
		pending.clear();
		std::vector<Candidate> candidates;
		for (int b = 0; b < count; b++) {
			look_at_joint(b, frame, turns[b], moves[b], candidates);
		}
		if (candidates.size() >= BODY_WIDE) {
			body_wide_count++;
			std::vector<Candidate> turning;
			std::copy_if(candidates.begin(), candidates.end(), std::back_inserter(turning), [](const Candidate &c) { return c.turn; });
			std::sort(turning.begin(), turning.end(), [](const Candidate &x, const Candidate &y) { return x.value / MAX(x.window, 1.0) > y.value / MAX(y.window, 1.0); });
			PackedStringArray names;
			for (size_t i = 0; i < MIN(turning.size(), (size_t)6); i++) {
				names.push_back(vformat("%s %.0f", joints[turning[i].bone].name.trim_prefix("mixamorig_"), turning[i].value));
			}
			const String list = String(", ").join(names);
			events.push_back({ phase, frame, "body", list, (double)candidates.size(), 0.0 });
			if (print_each) {
				UtilityFunctions::print(head(frame), vformat("body-wide jump: %d joints over their reference (%s deg)", (int64_t)candidates.size(), list));
			}
			candidates.clear();
		}
		pending = std::move(candidates);
	}
	have_last = true;
	for (int b = 0; b < count; b++) {
		joints[b].last_turn = turned[b];
		joints[b].last_place = globals[b].origin;
	}
	frame_count++;
	if (trace_file.is_valid()) {
		Dictionary all;
		for (int b = 0; b < count; b++) {
			const Vector3 p = globals[b].origin;
			const Quaternion q = turned[b];
			all[joints[b].name] = Array::make(Math::snapped((double)p.x, 0.0001), Math::snapped((double)p.y, 0.0001), Math::snapped((double)p.z, 0.0001), Math::snapped((double)q.x, 0.00001),
					Math::snapped((double)q.y, 0.00001), Math::snapped((double)q.z, 0.00001), Math::snapped((double)q.w, 0.00001));
		}
		Dictionary line;
		line["frame"] = frame;
		line["joints"] = all;
		trace_file->store_line(JSON::stringify(line));
	}
}

void LabJointRecorder::look_at_joint(int p_bone, int64_t p_frame, double p_turn, double p_move, std::vector<Candidate> &r_candidates) {
	std::deque<double> &turns = joints[p_bone].turns, &moves = joints[p_bone].moves;
	if (turns.size() >= WARMUP_FRAMES) {
		const double turn_ref = MAX(FLOOR_DEG, *std::max_element(turns.begin(), turns.end()) * MARGIN);
		if (p_turn > turn_ref) {
			r_candidates.push_back({ p_bone, true, p_turn, turn_ref / MARGIN, p_frame });
		}
		const double move_ref = MAX(FLOOR_METERS, *std::max_element(moves.begin(), moves.end()) * MARGIN);
		if (p_move > move_ref) {
			r_candidates.push_back({ p_bone, false, p_move * 100.0, move_ref / MARGIN * 100.0, p_frame });
		}
	}
	turns.push_back(p_turn);
	moves.push_back(p_move);
	if (turns.size() > WINDOW) {
		turns.pop_front();
		moves.pop_front();
	}
}

void LabJointRecorder::snap(const Candidate &p_candidate) {
	snap_count++;
	const String name = joints[p_candidate.bone].name, kind = p_candidate.turn ? "turn" : "move";
	events.push_back({ phase, p_candidate.frame, kind, name, p_candidate.value, p_candidate.window });
	const String key = vformat("%s %s", name, kind);
	const Worst now = { p_candidate.value, p_candidate.value / MAX(p_candidate.window, 0.001), p_candidate.window, p_candidate.frame };
	const auto found = std::find_if(worst.begin(), worst.end(), [&](const auto &p_entry) { return p_entry.first == key; });
	if (found == worst.end()) {
		worst.push_back({ key, now });
	} else if (now.value > found->second.value) {
		found->second = now;
	}
	if (print_each) {
		UtilityFunctions::print(head(p_candidate.frame), vformat("%s %s %.1f %s (window max %.1f)", name, kind, p_candidate.value, p_candidate.turn ? "deg" : "cm", p_candidate.window));
	}
}

void LabJointRecorder::forget() {
	have_last = false;
	pending.clear();
}

void LabJointRecorder::mark(const String &p_text) {
	if (print_each) {
		UtilityFunctions::print(head(Engine::get_singleton()->get_process_frames()), "mark: ", p_text);
	}
}

void LabJointRecorder::report(int p_top) {
	UtilityFunctions::print(vformat("[JointLog]%s %d frames, %d snaps (a spike that does not go on), %d fast motions (it goes on), %d body-wide jumps",
			label.is_empty() ? String() : " " + label, frame_count, snap_count, fast_count, body_wide_count));
	std::sort(worst.begin(), worst.end(), [](const auto &a, const auto &b) { return a.second.ratio > b.second.ratio; });
	for (int i = 0; i < MIN(p_top, (int)worst.size()); i++) {
		const Worst &one = worst[i].second;
		UtilityFunctions::print(vformat("  %-40s %7.1f (window max %.1f, ratio %.1f) first worst at f%d", worst[i].first, one.value, one.window, one.ratio, one.frame));
	}
}

void LabJointRecorder::_notification(int p_what) {
	if (p_what == NOTIFICATION_EXIT_TREE) {
		trace_file.unref();
		if (frame_count > 0) {
			report();
		}
	}
}

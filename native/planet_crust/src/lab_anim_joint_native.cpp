#include "lab_anim_joint_native.h"

#include "lab_stage_native.h"
#include "player_body_native.h"

#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/project_settings.hpp>

#include <algorithm>
#include <functional>

using namespace godot;

constexpr double MARGIN = 1.5; // a frame's turn over this many times the largest of the rest of the clip...
constexpr double FLOOR_DEGREES = 4.0; // ... and over this is flagged
constexpr double FLOOR_METERS = 0.04; // the same for a joint's move
constexpr double SEAM_FLOOR_DEGREES = 6.0; // the end of a looping clip against its start
constexpr double HARD_DEGREES = 45.0; // a snap that fails the check: over this...
constexpr double HARD_RATIO = 2.5; // ... and this many times the rest of the clip
constexpr double STRETCH_METERS = 0.02; // how far a bone's length may drift from its rest
constexpr double UNIT_TOLERANCE = 0.001;
const char *const TRACE_PATH = "user://animation_joints.jsonl";

LabTask AnimJointCheck::play() {
	list_all = lab_flag("--all");
	rate = MAX(lab_argument("--step", "60").to_float(), 1.0);
	traced = lab_argument("--bones").split(",", false);
	const PackedStringArray only = lab_argument("--clips").split(",", false);
	lab_floor(this, 30.0);
	Player *player = lab_player(this);
	co_await lab_process_frames(this, 8); // (the body builds its library on entering the tree)
	const Skeleton3D *skeleton = player->get_skeleton();
	for (int bone = 0; bone < skeleton->get_bone_count(); bone++) {
		bones.push_back({ skeleton->get_bone_name(bone), skeleton->get_bone_parent(bone), skeleton->get_bone_rest(bone) });
	}
	if (lab_flag("--trace")) {
		trace = FileAccess::open(TRACE_PATH, FileAccess::WRITE);
	}
	const Ref<AnimationLibrary> library = player->get_body()->anim_player->get_animation_library("moves");
	std::vector<String> clips;
	const TypedArray<StringName> names = library->get_animation_list();
	for (int i = 0; i < names.size(); i++) {
		if (only.is_empty() || only.has(names[i])) {
			clips.push_back(names[i]);
		}
	}
	std::sort(clips.begin(), clips.end());
	UtilityFunctions::print(vformat("ANIM_JOINT_CHECK %d clips, %d bones, %s samples a second", (int)clips.size(), (int)bones.size(), rate));
	for (const String &clip : clips) {
		check_clip(clip, library->get_animation(clip));
	}
	if (trace.is_valid()) {
		trace->close();
		UtilityFunctions::print("trace written to ", ProjectSettings::get_singleton()->globalize_path(TRACE_PATH));
	}
	report(clips.size(), lab_argument("--top", "25").to_int());
}

AnimJointCheck::Pose AnimJointCheck::pose_at(const Ref<Animation> &p_clip, double p_time) const {
	Pose pose(bones.size());
	std::vector<bool> done(bones.size());
	const std::function<const Transform3D &(int)> solve = [&](int p_bone) -> const Transform3D & { // (a parent may come after its child)
		Joint &joint = pose[p_bone];
		if (!done[p_bone]) {
			const Bone &bone = bones[p_bone];
			joint.turn = bone.turn_track >= 0 ? p_clip->rotation_track_interpolate(bone.turn_track, p_time) : bone.rest.basis.get_rotation_quaternion();
			joint.place = bone.place_track >= 0 ? p_clip->position_track_interpolate(bone.place_track, p_time) : bone.rest.origin;
			const Vector3 scale = bone.scale_track >= 0 ? p_clip->scale_track_interpolate(bone.scale_track, p_time) : bone.rest.basis.get_scale();
			const Transform3D local(Basis(joint.turn).scaled(scale), joint.place);
			joint.global = bone.parent >= 0 ? solve(bone.parent) * local : local;
			done[p_bone] = true;
		}
		return joint.global;
	};
	for (size_t bone = 0; bone < bones.size(); bone++) {
		solve(bone);
	}
	return pose;
}

void AnimJointCheck::check_clip(const String &p_name, const Ref<Animation> &p_clip) {
	for (Bone &bone : bones) {
		bone.turn_track = bone.place_track = bone.scale_track = -1;
	}
	for (int track = 0; track < p_clip->get_track_count(); track++) {
		const NodePath path = p_clip->track_get_path(track);
		const String name = path.get_subname_count() > 0 ? String(path.get_subname(0)) : String();
		const auto bone = std::find_if(bones.begin(), bones.end(), [&](const Bone &p_bone) { return p_bone.name == name; });
		if (bone == bones.end()) {
			continue;
		}
		const Animation::TrackType type = p_clip->track_get_type(track);
		if (type == Animation::TYPE_ROTATION_3D) {
			bone->turn_track = track;
		} else if (type == Animation::TYPE_POSITION_3D) {
			bone->place_track = track;
		} else if (type == Animation::TYPE_SCALE_3D) {
			bone->scale_track = track;
		}
	}
	const double length = p_clip->get_length();
	const double dt = 1.0 / rate;
	const int samples = MAX((int)Math::ceil(length / dt - 0.0001) + 1, 2);
	std::vector<Pose> frames;
	for (int i = 0; i < samples; i++) {
		const double time = MIN(i * dt, length);
		frames.push_back(pose_at(p_clip, time));
		if (trace.is_valid()) {
			trace_frame(p_name, i, time, frames.back());
		}
	}
	const bool looping = p_clip->get_loop_mode() != Animation::LOOP_NONE;
	int flags = 0;
	const auto largest_two = [](const std::vector<double> &p_values) {
		std::pair<double, double> top(0.0, 0.0);
		for (double value : p_values) {
			if (value > top.first) {
				top = { value, top.first };
			} else if (value > top.second) {
				top.second = value;
			}
		}
		return top;
	};
	for (size_t b = 0; b < bones.size(); b++) {
		const String &name = bones[b].name;
		std::map<String, Snap> worst; // per kind, unless all are listed
		const auto flag = [&](int p_frame, const char *p_kind, double p_value, double p_others) {
			const Snap snap = { p_name, name, p_kind, p_frame, p_frame * dt, p_value, p_others };
			flags++;
			if (list_all) {
				snaps.push_back(snap);
			} else if (worst.count(p_kind) == 0 || p_value > worst[p_kind].value) {
				worst[p_kind] = snap;
			}
		};
		std::vector<double> turns, moves; // from each frame to the next
		double stretch = 0.0;
		for (int i = 0; i < samples; i++) {
			const Joint &now = frames[i][b];
			stretch = MAX(stretch, (double)Math::abs(now.place.length() - bones[b].rest.origin.length()));
			if (i == 0) {
				continue;
			}
			if (!now.turn.is_finite()) {
				insane.push_back(vformat("%s frame %d %s: rotation not finite", p_name, i, name));
				turns.push_back(0.0);
				moves.push_back(0.0);
				continue;
			}
			if (Math::abs(now.turn.length() - 1.0) > UNIT_TOLERANCE) {
				insane.push_back(vformat("%s frame %d %s: rotation length %.4f", p_name, i, name, now.turn.length()));
			}
			if (!now.global.origin.is_finite()) {
				insane.push_back(vformat("%s frame %d %s: position not finite", p_name, i, name));
			}
			turns.push_back(lab_degrees_between(frames[i - 1][b].turn, now.turn));
			moves.push_back(frames[i - 1][b].global.origin.distance_to(now.global.origin));
		}
		if (stretch > STRETCH_METERS && bones[b].parent >= 0 && bones[b].place_track >= 0) {
			notes.push_back(vformat("%s %s: bone length drifts %.1f cm from its rest length", p_name, name, stretch * 100.0));
		}
		const std::pair<double, double> top_turn = largest_two(turns), top_move = largest_two(moves);
		for (size_t k = 0; k < turns.size(); k++) {
			const double other_turn = turns[k] == top_turn.first ? top_turn.second : top_turn.first;
			const double other_move = moves[k] == top_move.first ? top_move.second : top_move.first;
			if (turns[k] > FLOOR_DEGREES && turns[k] > MARGIN * other_turn) {
				flag(k + 1, "turn", turns[k], other_turn);
			}
			if (moves[k] > FLOOR_METERS && moves[k] > MARGIN * other_move) {
				flag(k + 1, "move", moves[k] * 100.0, other_move * 100.0);
			}
		}
		if (looping && samples > 3) { // (the jump from the clip's last pose to its first, as a looping animation shows it)
			const double seam = lab_degrees_between(frames[samples - 1][b].turn, frames[0][b].turn);
			if (seam > SEAM_FLOOR_DEGREES && seam > MARGIN * MAX(top_turn.first, 0.5)) {
				flag(0, "seam", seam, top_turn.first);
			}
		}
		for (const auto &one : worst) {
			snaps.push_back(one.second);
		}
	}
	samples_done += samples;
	UtilityFunctions::print(vformat("  %-34s %6.2f s %4d samples  loop=%s  flags=%d", p_name, length, samples, looping ? "yes" : "no", flags));
}

void AnimJointCheck::trace_frame(const String &p_clip, int p_frame, double p_time, const Pose &p_pose) {
	Dictionary joints;
	for (size_t b = 0; b < p_pose.size(); b++) {
		if (!traced.is_empty() && !traced.has(bones[b].name)) {
			continue;
		}
		const Vector3 at = p_pose[b].global.origin;
		const Quaternion turn = p_pose[b].turn;
		Array values;
		for (int i = 0; i < 3; i++) {
			values.push_back(Math::snapped((double)at[i], 0.0001));
		}
		for (int i = 0; i < 4; i++) {
			values.push_back(Math::snapped((double)turn[i], 0.00001));
		}
		joints[bones[b].name] = values;
	}
	Dictionary line;
	line["clip"] = p_clip;
	line["frame"] = p_frame;
	line["t"] = Math::snapped(p_time, 0.0001);
	line["joints"] = joints;
	trace->store_line(JSON::stringify(line));
}

void AnimJointCheck::report(int p_clips, int p_top) {
	std::stable_sort(snaps.begin(), snaps.end(), [](const Snap &p_a, const Snap &p_b) { return p_a.ratio() > p_b.ratio(); });
	UtilityFunctions::print(vformat("\n%d clips, %d samples, %d flagged joints/kinds", p_clips, samples_done, (int)snaps.size()));
	UtilityFunctions::print("worst snaps (ratio = this frame against the largest of the rest of the clip):");
	int hard = 0;
	for (size_t i = 0; i < snaps.size(); i++) {
		const Snap &snap = snaps[i];
		const bool moved = snap.kind == "move";
		const bool is_hard = !moved && snap.value > HARD_DEGREES && snap.ratio() >= HARD_RATIO;
		hard += is_hard ? 1 : 0;
		if ((int)i < p_top || list_all) {
			UtilityFunctions::print(vformat("  %-30s f%-4d t=%.3f %-22s %-5s %7.1f %s  (rest of clip max %.1f, ratio %.1f)%s", snap.clip, snap.frame, snap.time, snap.bone, snap.kind, snap.value, moved ? "cm" : "deg", snap.others,
					snap.ratio(), is_hard ? "  HARD" : ""));
		}
	}
	for (int i = 0; i < notes.size(); i++) {
		UtilityFunctions::print("  note: ", notes[i]);
	}
	for (int i = 0; i < insane.size(); i++) {
		UtilityFunctions::print("  SANITY: ", insane[i]);
	}
	const bool passed = hard == 0 && insane.is_empty();
	UtilityFunctions::print(vformat("ANIM_JOINT_CHECK %s hard_snaps=%d sanity=%d notes=%d", passed ? "PASS" : "FAIL", hard, insane.size(), notes.size()));
	get_tree()->quit(passed ? 0 : 1);
}

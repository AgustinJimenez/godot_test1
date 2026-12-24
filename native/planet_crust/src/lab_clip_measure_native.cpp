// The clip viewer's numbers: `measure=` (floating feet, slides, snaps and pops), `handplay`, `meshclip=` and `knees=` (see lab_clip_viewer_native.h).
#include "lab_clip_viewer_native.h"

#include "arm_clearance_native.h"
#include "foot_ik_modifier_native.h"

#include <godot_cpp/classes/mesh.hpp>

#include <algorithm>

using namespace godot;

// ---- a skinned mesh on the CPU

std::vector<MeshInstance3D *> godot::clip_meshes(Node *p_under) {
	std::vector<MeshInstance3D *> found;
	const TypedArray<Node> nodes = p_under->find_children("*", "MeshInstance3D", true, false);
	for (int i = 0; i < nodes.size(); i++) {
		found.push_back(Object::cast_to<MeshInstance3D>(nodes[i]));
	}
	return found;
}

bool ClipSkin::read(MeshInstance3D *p_mesh, const Skeleton3D *p_skeleton, int p_surface) {
	const Ref<Skin> skin = p_mesh->get_skin();
	const Ref<Mesh> shape = p_mesh->get_mesh();
	if (skin.is_null() || shape.is_null() || shape->get_surface_count() <= p_surface) {
		return false;
	}
	const Array arrays = shape->surface_get_arrays(p_surface);
	if (arrays[Mesh::ARRAY_BONES].get_type() == Variant::NIL) {
		return false;
	}
	mesh = p_mesh;
	vertices = arrays[Mesh::ARRAY_VERTEX];
	normals = arrays[Mesh::ARRAY_NORMAL];
	bones = arrays[Mesh::ARRAY_BONES];
	weights = arrays[Mesh::ARRAY_WEIGHTS];
	if (bones.is_empty() || vertices.is_empty()) {
		return false;
	}
	influences = bones.size() / vertices.size();
	for (int i = 0; i < skin->get_bind_count(); i++) {
		const int bone = skin->get_bind_bone(i); // (or the skin binds by name)
		bind_bones.push_back(bone >= 0 ? bone : p_skeleton->find_bone(skin->get_bind_name(i)));
		bind_poses.push_back(skin->get_bind_pose(i));
	}
	return true;
}

double ClipSkin::share(int p_vertex, const std::vector<int> &p_bones) const {
	double sum = 0.0;
	for (int k = p_vertex * influences; k < (p_vertex + 1) * influences; k++) {
		if (weights[k] > 0.0 && std::find(p_bones.begin(), p_bones.end(), bind_bones[bones[k]]) != p_bones.end()) {
			sum += weights[k];
		}
	}
	return sum;
}

void ClipSkin::pose(const Skeleton3D *p_skeleton) {
	now.resize(bind_bones.size());
	for (size_t i = 0; i < now.size(); i++) {
		now[i] = bind_bones[i] >= 0 ? p_skeleton->get_bone_global_pose(bind_bones[i]) * bind_poses[i] : Transform3D();
	}
}

Vector3 ClipSkin::at(int p_vertex) const {
	Vector3 sum;
	for (int k = p_vertex * influences; k < (p_vertex + 1) * influences; k++) {
		if (weights[k] > 0.0) {
			sum += now[bones[k]].xform(vertices[p_vertex]) * weights[k];
		}
	}
	return sum;
}

Vector3 ClipSkin::normal(int p_vertex) const {
	Vector3 sum;
	for (int k = p_vertex * influences; k < (p_vertex + 1) * influences; k++) {
		if (weights[k] > 0.0) {
			sum += now[bones[k]].basis.xform(normals[p_vertex]) * weights[k];
		}
	}
	return sum.normalized();
}

// ---- the places of some bones as the skeleton's modifiers leave them

void ClipViewer::watch(const std::vector<int> &p_bones) {
	watched = p_bones;
	watched_at.clear();
	const Callable updated = callable_mp(this, &ClipViewer::on_skeleton_updated);
	if (!skeleton->is_connected("skeleton_updated", updated)) {
		skeleton->connect("skeleton_updated", updated);
	}
}

void ClipViewer::on_skeleton_updated() {
	watched_at.resize(watched.size());
	for (size_t i = 0; i < watched.size(); i++) {
		watched_at[i] = skeleton->get_global_transform().xform(skeleton->get_bone_global_pose(watched[i]).origin);
	}
}

// ---- measure=

namespace {
constexpr double FPS = 60.0;
constexpr double LOW = 0.03; // m above the floor (the lowest the toes ever go): a toe this low is planted
constexpr double SNAP_DEGREES = 18.0; // a bone that turns more than this in one frame is a snap

struct Turned {
	double degrees;
	int frame;
	String bone;
	double around = 0.0; // what its neighbour frames turn
};

void biggest_first(std::vector<Turned> &r_turns) {
	std::stable_sort(r_turns.begin(), r_turns.end(), [](const Turned &p_a, const Turned &p_b) { return p_a.degrees > p_b.degrees; });
}

double flat_length(const Vector3 &p_vector) {
	return Vector2(p_vector.x, p_vector.z).length();
}

// The bones of pose_figures(), in this order.
enum { PELVIS, NECK, HEAD, L_HIP, L_KNEE, L_ANKLE, L_SHOULDER, L_ELBOW, L_WRIST, R_HIP, R_KNEE, R_ANKLE, R_SHOULDER, R_ELBOW, R_WRIST };
const char *const POSE_ROLES[] = { "Hips", "Neck", "Head", "LeftUpLeg", "LeftLeg", "LeftFoot", "LeftArm", "LeftForeArm", "LeftHand", "RightUpLeg", "RightLeg", "RightFoot", "RightArm", "RightForeArm", "RightHand" };

using Figures = std::vector<std::pair<String, double>>;

double degrees_apart(const Vector3 &p_a, const Vector3 &p_b) {
	return Math::rad_to_deg(p_a.normalized().angle_to(p_b.normalized()));
}

// The numbers of tools/gvhmr/pose_summary.py for one frame: angles, and proportions of the leg, in the frame of the body's own facing.
Figures pose_figures(const std::vector<Vector3> &j) {
	Vector3 forward = (j[L_HIP] - j[R_HIP]).cross(Vector3(0, 1, 0));
	forward.y = 0.0;
	forward = forward.normalized();
	const Vector3 left = Vector3(0, 1, 0).cross(forward);
	const double leg = 0.5 * (j[L_HIP].distance_to(j[L_KNEE]) + j[L_KNEE].distance_to(j[L_ANKLE]) + j[R_HIP].distance_to(j[R_KNEE]) + j[R_KNEE].distance_to(j[R_ANKLE]));
	Figures out;
	out.emplace_back("pelvis_height / leg", (j[PELVIS].y - MIN(j[L_ANKLE].y, j[R_ANKLE].y)) / leg);
	for (int side = 0; side < 2; side++) {
		const Vector3 *of = &j[side == 0 ? L_HIP : R_HIP]; // hip, knee, ankle, shoulder, elbow, wrist
		const String name = side == 0 ? "l" : "r";
		const Vector3 thigh = of[1] - of[0];
		out.emplace_back(name + String("_knee flexion"), 180.0 - degrees_apart(of[0] - of[1], of[2] - of[1]));
		out.emplace_back(name + String("_thigh from down"), degrees_apart(thigh, Vector3(0, -1, 0)));
		out.emplace_back(name + String("_thigh out (deg, +outward)"), Math::rad_to_deg(Math::atan2(thigh.dot(left) * (side == 0 ? 1.0 : -1.0), (double)-thigh.y)));
		out.emplace_back(name + String("_elbow bend"), 180.0 - degrees_apart(of[3] - of[4], of[5] - of[4]));
		out.emplace_back(name + String("_wrist to knee (leg)"), of[5].distance_to(of[1]) / leg);
		out.emplace_back(name + String("_wrist above knee (leg)"), (of[5].y - of[1].y) / leg);
	}
	const Vector3 torso = j[NECK] - j[PELVIS];
	const Vector3 head = j[HEAD] - j[NECK];
	const Vector3 apart = j[L_ANKLE] - j[R_ANKLE];
	const Vector3 ankles = (j[L_ANKLE] + j[R_ANKLE]) * 0.5;
	const Vector3 hips = (j[L_HIP] + j[R_HIP]) * 0.5;
	const Vector3 knees = (j[L_KNEE] + j[R_KNEE]) * 0.5;
	const Vector3 shoulders = (j[L_SHOULDER] + j[R_SHOULDER]) * 0.5;
	const auto ahead = [&](const Vector3 &p_point) { return (p_point - ankles).dot(forward) / leg; };
	const auto above = [&](const Vector3 &p_point) { return (p_point.y - ankles.y) / leg; };
	out.emplace_back("torso lean (deg from vertical, + forward)", Math::rad_to_deg(Math::atan2((double)torso.dot(forward), (double)torso.y)));
	out.emplace_back("head pitch (deg from vertical, + forward)", Math::rad_to_deg(Math::atan2((double)head.dot(forward), (double)head.y)));
	out.emplace_back("feet apart (leg)", Math::abs(apart.dot(left)) / leg);
	out.emplace_back("hips apart (leg)", Math::abs((j[L_HIP] - j[R_HIP]).dot(left)) / leg);
	out.emplace_back("foot stagger (leg, + left foot ahead)", apart.dot(forward) / leg);
	out.emplace_back("pelvis behind the feet mid (leg)", -ahead(j[PELVIS]));
	out.emplace_back("hip joints height above ankles (leg)", above(hips));
	out.emplace_back("shoulders height above ankles (leg)", above(shoulders));
	out.emplace_back("head height above ankles (leg)", above(j[HEAD]));
	out.emplace_back("shoulders ahead of the feet (leg)", ahead(shoulders));
	out.emplace_back("head ahead of the feet (leg)", ahead(j[HEAD]));
	out.emplace_back("hips ahead of the feet (leg)", ahead(hips));
	out.emplace_back("knees ahead of the feet (leg)", ahead(knees));
	out.emplace_back("knees height above ankles (leg)", above(knees));
	out.emplace_back("wrists apart (leg)", j[L_WRIST].distance_to(j[R_WRIST]) / leg);
	out.emplace_back("shoulder width (leg)", j[L_SHOULDER].distance_to(j[R_SHOULDER]) / leg);
	return out;
}

// What the feet do over a clip, one toe and one ankle place per frame and side.
void report_feet(const std::vector<Vector3> p_toes[2], const std::vector<Vector3> p_ankles[2]) {
	const int frames = p_toes[0].size();
	double floor = 1e9;
	for (int side = 0; side < 2; side++) {
		for (const Vector3 &toe : p_toes[side]) {
			floor = MIN(floor, (double)toe.y);
		}
	}
	double lowest = 1e9, highest = -1e9, worst_float = 0.0;
	int both_off = 0;
	for (int f = 0; f < frames; f++) {
		const double lower = MIN(p_toes[0][f].y, p_toes[1][f].y);
		lowest = MIN(lowest, lower);
		highest = MAX(highest, lower);
		if (lower - floor > LOW) {
			both_off++;
			worst_float = MAX(worst_float, lower - floor);
		}
	}
	int planted[2] = {};
	double slides[2] = {}, steps[2] = {}; // of a planted toe: the longest way it slid in one stance, its biggest move in one frame
	for (int side = 0; side < 2; side++) {
		const std::vector<Vector3> &toes = p_toes[side];
		int start = -1;
		for (int f = 0; f <= frames; f++) {
			const bool on = f < frames && toes[f].y - floor < LOW && p_ankles[side][f].y - floor < 0.12;
			if (on) {
				planted[side]++;
				start = start < 0 ? f : start;
				if (f > 0 && toes[f - 1].y - floor < LOW) {
					steps[side] = MAX(steps[side], flat_length(toes[f] - toes[f - 1]));
				}
			} else if (start >= 0) {
				slides[side] = MAX(slides[side], flat_length(toes[f - 1] - toes[start]));
				start = -1;
			}
		}
	}
	UtilityFunctions::print(vformat("  feet: planted frames L %d R %d | both off the floor %d frames (up to %.0f cm) | planted toe slides L %.1f R %.1f cm, biggest 1-frame step L %.1f R %.1f cm",
			planted[0], planted[1], both_off, worst_float * 100.0, slides[0] * 100.0, slides[1] * 100.0, steps[0] * 100.0, steps[1] * 100.0));
	UtilityFunctions::print(vformat("  lower toe height above the ground: from %.1f to %.1f cm", lowest * 100.0, highest * 100.0));
}
} // namespace

LabTask ClipViewer::measure_clips(PackedStringArray p_names) {
	for (int i = 0; i < p_names.size(); i++) {
		const String name = p_names[i];
		const auto found = std::find(clips.begin(), clips.end(), name);
		if (found == clips.end()) {
			UtilityFunctions::print(vformat("CLIPCHECK %s: not in the library", name));
			continue;
		}
		pick(int(found - clips.begin()));
		ArmClearance *arms = Object::cast_to<ArmClearance>(skeleton->get_node_or_null("ArmClearance"));
		if (arms != nullptr) {
			arms->reset_peak();
		}
		if (lab_flag("handplay")) {
			co_await hand_play(name);
			continue;
		}
		co_await measure(name);
		if (arms != nullptr) {
			UtilityFunctions::print(vformat("ARMCLEAR %s: deepest point inside the body %.1f cm, still inside after the correction %.1f cm, biggest correction %.1f deg", name, arms->get_peak_push() * 100.0,
					arms->get_peak_residual() * 100.0, arms->get_peak_correction_deg()));
		}
	}
	get_tree()->quit();
}

LabTask ClipViewer::measure(String p_name) {
	player->play(p_name);
	player->pause();
	const double length = player->get_current_animation_length();
	const int frames = MAX(2, (int)Math::round(length * FPS));
	const int bone_count = skeleton->get_bone_count();
	std::vector<int> pose_bones;
	for (const char *role : POSE_ROLES) {
		pose_bones.push_back(clip_bone(skeleton, roles, role));
	}
	std::vector<int> arm_bones;
	for (int bone = 0; bone < bone_count; bone++) {
		const String name = skeleton->get_bone_name(bone);
		bool finger = false;
		for (const char *word : { "HandThumb", "HandIndex", "HandMiddle", "HandRing", "HandPinky" }) {
			finger = finger || name.contains(word);
		}
		if (!finger && (name.contains("Arm") || name.contains("Hand") || name.contains("Shoulder"))) {
			arm_bones.push_back(bone);
		}
	}
	const int toes[2] = { clip_bone(skeleton, roles, "LeftToeBase"), clip_bone(skeleton, roles, "RightToeBase") };
	std::vector<Vector3> toe_path[2], ankle_path[2], hips_path;
	std::vector<std::vector<Quaternion>> before(bone_count); // per bone and frame, its own rotation before the skeleton's modifiers
	std::vector<std::vector<Quaternion>> after(arm_bones.size()); // ... and after them, of the arms (ArmClearance moves them)
	Figures sums;
	int summed = 0;
	const bool hand_path = lab_flag("handpath");
	watch(pose_bones);
	for (int f = 0; f < frames; f++) {
		player->seek(MIN(f / FPS, length - 0.0005), true);
		co_await lab_process_frames(this, 2); // (the modifiers run at the end of a frame)
		const auto place = [&](int p_bone) { return skeleton->get_global_transform().xform(skeleton->get_bone_global_pose(p_bone).origin); };
		for (int side = 0; side < 2; side++) {
			toe_path[side].push_back(place(toes[side]));
			ankle_path[side].push_back(place(pose_bones[side == 0 ? L_ANKLE : R_ANKLE]));
		}
		hips_path.push_back(place(pose_bones[PELVIS]));
		if (!watched_at.empty()) {
			if (hand_path) {
				const Vector3 l = watched_at[L_WRIST], r = watched_at[R_WRIST];
				UtilityFunctions::print(vformat("HANDPATH %d %.4f %.4f %.4f ", f, l.x, l.y, l.z) + vformat("%.4f %.4f %.4f", r.x, r.y, r.z));
			}
			const Figures figures = pose_figures(watched_at);
			if (sums.empty()) {
				sums = figures;
			} else {
				for (size_t i = 0; i < sums.size(); i++) {
					sums[i].second += figures[i].second;
				}
			}
			summed++;
		}
		for (size_t i = 0; i < arm_bones.size(); i++) {
			const int parent = skeleton->get_bone_parent(arm_bones[i]);
			const Basis global = skeleton->get_bone_global_pose(arm_bones[i]).basis;
			after[i].push_back((parent < 0 ? global : skeleton->get_bone_global_pose(parent).basis.inverse() * global).get_rotation_quaternion());
		}
		for (int bone = 0; bone < bone_count; bone++) {
			before[bone].push_back(skeleton->get_bone_pose_rotation(bone));
		}
	}
	skeleton->disconnect("skeleton_updated", callable_mp(this, &ClipViewer::on_skeleton_updated));

	UtilityFunctions::print(vformat("CLIPCHECK %s  %.2f s  %d frames", p_name, length, frames));
	report_feet(toe_path, ankle_path);
	double hips_jump = 0.0;
	int hips_at = 0;
	for (int f = 0; f < frames; f++) {
		const double moved = hips_path[f].distance_to(hips_path[(f + 1) % frames]);
		if (moved > hips_jump) {
			hips_jump = moved;
			hips_at = f;
		}
	}
	UtilityFunctions::print(vformat("  hips: biggest 1-frame move %.1f cm at frame %d", hips_jump * 100.0, hips_at));

	// the turn of each bone from every frame to the next, the seam from the last to the first too
	std::vector<Turned> snaps, pops, arm_turns;
	const auto turns_of = [&](const std::vector<Quaternion> &p_rotations) {
		std::vector<double> turns;
		for (int f = 0; f < frames; f++) {
			turns.push_back(lab_degrees_between(p_rotations[f], p_rotations[(f + 1) % frames]));
		}
		return turns;
	};
	for (int bone = 0; bone < bone_count; bone++) {
		const std::vector<double> turns = turns_of(before[bone]);
		const String name = skeleton->get_bone_name(bone);
		for (int f = 0; f < frames; f++) {
			if (turns[f] > SNAP_DEGREES) {
				snaps.push_back({ turns[f], f, name });
			}
			std::vector<double> around;
			for (int k : { -3, -2, -1, 1, 2, 3 }) {
				around.push_back(turns[Math::posmod(f + k, frames)]);
			}
			std::sort(around.begin(), around.end());
			if (f < frames - 1 && turns[f] > 4.0 && turns[f] > 5.0 * MAX(around[3], 0.3)) { // (a small snap the plain limit misses)
				pops.push_back({ turns[f], f, name, around[3] });
			}
		}
	}
	for (size_t i = 0; i < arm_bones.size(); i++) {
		const std::vector<double> turns = turns_of(after[i]);
		const auto most = std::max_element(turns.begin(), turns.end());
		arm_turns.push_back({ *most, int(most - turns.begin()), skeleton->get_bone_name(arm_bones[i]) });
	}
	biggest_first(snaps);
	biggest_first(pops);
	biggest_first(arm_turns);
	UtilityFunctions::print(vformat("  snaps (>%.0f deg in one frame): %d", SNAP_DEGREES, (int)snaps.size()));
	for (size_t i = 0; i < MIN(snaps.size(), (size_t)5); i++) {
		UtilityFunctions::print(vformat("    %.0f deg  %s  frame %d%s", snaps[i].degrees, snaps[i].bone, snaps[i].frame, snaps[i].frame == frames - 1 ? " (the loop seam)" : ""));
	}
	if (lab_flag("pose")) {
		UtilityFunctions::print("  POSE (mean over the clip)");
		for (const auto &figure : sums) {
			UtilityFunctions::print(vformat("    %-44s %8.2f", figure.first, figure.second / summed));
		}
	}
	if (lab_flag("armturns")) {
		UtilityFunctions::print("  ARMTURNS (the biggest one-frame turn of each arm / hand bone, after the modifiers)");
		for (size_t i = 0; i < MIN(arm_turns.size(), (size_t)10); i++) {
			UtilityFunctions::print(vformat("    %5.1f deg  %-28s frame %d", arm_turns[i].degrees, arm_turns[i].bone, arm_turns[i].frame));
		}
	}
	UtilityFunctions::print(vformat("  pops (one frame >4 deg and >5x its neighbours): %d", (int)pops.size()));
	for (size_t i = 0; i < MIN(pops.size(), (size_t)6); i++) {
		UtilityFunctions::print(vformat("    %.1f deg (neighbours %.1f)  %s  frame %d", pops[i].degrees, pops[i].around, pops[i].bone, pops[i].frame));
	}
}

// Plays the clip for real three times (run it with --fixed-fps 60) and prints each frame the hands after the modifiers: HANDPLAY time, then x y z of the left hand, the right hand, the left
// thumb's tip and the right one's. Run with armclear=1 and armclear=0, the difference is what ArmClearance does.
LabTask ClipViewer::hand_play(String p_name) {
	player->play(p_name);
	player->set_speed_scale(1.0);
	std::vector<int> bones;
	for (const char *side : { "Left", "Right" }) {
		bones.push_back(clip_bone(skeleton, roles, String(side) + "Hand"));
	}
	for (int side = 0; side < 2; side++) {
		const String hand = skeleton->get_bone_name(bones[side]);
		const int tip = skeleton->find_bone(hand + String("Thumb4"));
		bones.push_back(tip >= 0 ? tip : skeleton->find_bone(hand + String("Thumb3")));
	}
	watch(bones);
	watched_at.resize(bones.size());
	const double lasts = player->get_current_animation_length() * 3;
	for (double elapsed = 0.0; elapsed < lasts;) {
		co_await lab_process_frame(this);
		elapsed += 1.0 / FPS;
		String row = vformat("HANDPLAY %.4f", player->get_current_animation_position());
		for (const Vector3 &point : watched_at) {
			row += vformat(" %.4f %.4f %.4f", point.x, point.y, point.z);
		}
		UtilityFunctions::print(row);
	}
}

// ---- meshclip=

// The hands against the REAL skinned meshes, not the capsules: every frame the vertices of the pieces that cover the legs are posed, and for the points of the hands (wrist, middle, fingertips)
// the nearest vertex and its normal give a signed gap (negative: inside the mesh). Prints the worst ones.
LabTask ClipViewer::mesh_clip_report(String p_name) {
	pick(int(std::find(clips.begin(), clips.end(), p_name) - clips.begin()));
	player->set_speed_scale(0.0);
	std::vector<int> legs;
	for (const char *role : { "Hips", "LeftUpLeg", "RightUpLeg", "LeftLeg", "RightLeg", "Spine" }) {
		legs.push_back(clip_bone(skeleton, roles, role));
	}
	struct Piece {
		ClipSkin skin;
		std::vector<int> region;
	};
	std::vector<Piece> pieces;
	for (MeshInstance3D *mesh : clip_meshes(character)) {
		const String name = mesh->get_name();
		Piece piece;
		if (name == "Eyes" || name == "Brows" || name == "Lashes" || !piece.skin.read(mesh, skeleton)) {
			continue;
		}
		for (int v = 0; v < piece.skin.vertices.size(); v++) {
			if (piece.skin.share(v, legs) > 0.5) {
				piece.region.push_back(v);
			}
		}
		if (piece.region.size() > 400) {
			pieces.push_back(std::move(piece));
		}
	}
	struct Gap {
		String where;
		double gap, distance, at;
	};
	std::vector<Gap> worst;
	const double length = player->get_current_animation_length();
	// (consecutive frames, like playing: the arm clearance eases from one pose to the next, so a coarser step would measure its lag and not the clip)
	for (double t = 0.0; t < length; t += 1.0 / FPS) {
		player->seek(t, true);
		co_await LabSignal(skeleton, "skeleton_updated");
		if (t < 0.1) { // (the arm clearance has no history yet)
			continue;
		}
		std::vector<std::pair<String, Vector3>> points;
		const auto place = [&](int p_bone) { return skeleton->get_bone_global_pose(p_bone).origin; };
		for (const char *side : { "Left", "Right" }) {
			const int hand = clip_bone(skeleton, roles, String(side) + "Hand");
			const String bone = skeleton->get_bone_name(hand);
			points.emplace_back(String(side) + " wrist", place(hand));
			points.emplace_back(String(side) + " hand middle", (place(hand) + place(skeleton->find_bone(bone + String("Middle1")))) * 0.5);
			for (const char *finger : { "Thumb", "Index", "Middle", "Ring", "Pinky" }) { // (the end bone of each finger; some rigs stop at three bones)
				int tip = skeleton->find_bone(bone + String(finger) + "4");
				tip = tip >= 0 ? tip : skeleton->find_bone(bone + String(finger) + "3");
				if (tip >= 0) {
					points.emplace_back(vformat("%s %s tip", side, String(finger).to_lower()), place(tip));
				}
			}
		}
		for (Piece &piece : pieces) {
			piece.skin.pose(skeleton);
			std::vector<std::pair<double, int>> nearest(points.size(), { 1e9, -1 });
			std::vector<Vector3> nearest_at(points.size());
			for (int v : piece.region) {
				const Vector3 at = piece.skin.at(v);
				for (size_t i = 0; i < points.size(); i++) {
					const double distance = at.distance_to(points[i].second);
					if (distance < nearest[i].first) {
						nearest[i] = { distance, v };
						nearest_at[i] = at;
					}
				}
			}
			for (size_t i = 0; i < points.size(); i++) {
				if (nearest[i].first >= 0.12) {
					continue;
				}
				const Gap gap = { vformat("%s | %s", piece.skin.mesh->get_name(), points[i].first), (points[i].second - nearest_at[i]).dot(piece.skin.normal(nearest[i].second)), nearest[i].first, t };
				const auto known = std::find_if(worst.begin(), worst.end(), [&](const Gap &p_other) { return p_other.where == gap.where; });
				if (known == worst.end()) {
					worst.push_back(gap);
				} else if (gap.gap < known->gap) {
					*known = gap;
				}
			}
		}
	}
	UtilityFunctions::print(vformat("MESHCLIP %s: worst signed gap per piece and point (negative = the point is inside that mesh), clip of %.1f s", p_name, length));
	std::stable_sort(worst.begin(), worst.end(), [](const Gap &p_a, const Gap &p_b) { return p_a.gap < p_b.gap; });
	for (size_t i = 0; i < MIN(worst.size(), (size_t)14); i++) {
		UtilityFunctions::print(vformat("MESHCLIP   %-34s gap %+.1f cm at %.1f s (nearest vertex %.1f cm)", worst[i].where, worst[i].gap * 100.0, worst[i].at, worst[i].distance * 100.0));
	}
	get_tree()->quit();
}

// ---- knees=

void ClipViewer::knee_sample() {
	const auto place = [this](const String &p_role) { // (where the IK leaves the bone: the plain pose does not have it)
		const int bone = clip_bone(skeleton, roles, p_role);
		if (ik != nullptr && ik->get_final_pose().has(bone)) {
			return Transform3D(ik->get_final_pose()[bone]).origin;
		}
		return skeleton->get_bone_global_pose(bone).origin;
	};
	std::vector<std::pair<String, double>> row = { { "pelvis", place("Hips").y } };
	for (const String side : { "Left", "Right" }) {
		const Vector3 knee = place(side + String("Leg")), foot = place(side + String("Foot"));
		row.emplace_back(side + String("_knee"), Math::rad_to_deg((place(side + String("UpLeg")) - knee).angle_to(foot - knee)));
		row.emplace_back(side + String("_ankle"), foot.y);
	}
	if (ik != nullptr) {
		row.emplace_back("pelvis_drop", ik->get_debug_pelvis_drop());
		if (options.text("knees") == "2") {
			String line = vformat("TRACE t=%.2f drop=%.3f", knee_time, ik->get_debug_pelvis_drop());
			for (const char *side : { "left", "right" }) {
				const auto height = [side](const Dictionary &p_of) {
					const Variant value = p_of.get(side, Variant());
					return value.get_type() == Variant::VECTOR3 ? String(vformat("%.3f", Vector3(value).y)) : String(value);
				};
				const Array plan = ik->get_debug_stance_plan().get(side, Array());
				line += vformat(" | %s anim_y=%s target_y=%s plant=%s", side, height(ik->get_debug_animated_ankle()), height(ik->get_debug_target()), ik->get_debug_plant_weight().get(side, Variant()));
				line += vformat(" state=%s skip=%s", ik->get_debug_state().get(side, Variant()), ik->get_debug_skip_reason().get(side, Variant()));
				line += vformat(" plan=%.3f reach=%s", plan.is_empty() ? -1.0 : double(Array(plan[0])[1]), ik->get_debug_reach_check().get(side, Variant()));
			}
			UtilityFunctions::print(line);
		}
	}
	knee_figures.resize(row.size());
	for (size_t i = 0; i < row.size(); i++) {
		KneeFigure &figure = knee_figures[i];
		figure.name = row[i].first;
		figure.total += row[i].second;
		figure.low = MIN(figure.low, row[i].second);
		figure.high = MAX(figure.high, row[i].second);
		figure.count++;
	}
}

void ClipViewer::knee_report() {
	String line = vformat("KNEES clip=%s ik=%s ankle_height=%.3f", clips[index], ik != nullptr && ik->get_enabled(), ik != nullptr ? ik->get_ankle_height() : 0.0);
	for (const KneeFigure &figure : knee_figures) {
		line += vformat("  %s %.3f [%.3f..%.3f]", figure.name, figure.total / figure.count, figure.low, figure.high);
	}
	UtilityFunctions::print(line);
	get_tree()->quit();
}

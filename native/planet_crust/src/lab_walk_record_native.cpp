// What stands beside the walk of the procedural walk lab: the marks of its plan, the raw source body, and its two logs.

#include "lab_walk_native.h"

#include "lab_check_native.h"
#include "lab_stage_native.h"

#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/label3d.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/project_settings.hpp>

using namespace godot;

// --- the marks ---

void WalkStepMarks::_ready() {
	Ref<PlaneMesh> print;
	print.instantiate();
	print->set_size(Vector2(0.10, 0.18)); // m, longer the way it walks
	for (MeshInstance3D *&mark : marks) {
		const Ref<StandardMaterial3D> material = lab_paint(Color());
		material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
		material->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
		material->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
		mark = lab_mesh(this, print, Vector3(), material);
	}
}

void WalkStepMarks::show_marks(bool p_shown) {
	shown = p_shown;
	for (MeshInstance3D *mark : marks) {
		mark->set_visible(shown);
	}
}

void WalkStepMarks::reset() {
	previous.clear();
	stable = true;
	shifts = 0;
}

void WalkStepMarks::_process(double) {
	if (!shown) {
		return;
	}
	const Color sides[2] = { Color(0.62, 0.2, 1.0), Color(0.2, 0.45, 1.0) };
	const WalkStepPlan &plan = walk->plan();
	watch(plan);
	for (int i = 0; i < MARKS; i++) {
		marks[i]->set_visible(i < plan.size());
		if (i < plan.size()) {
			Vector3 at = plan.at(i).target;
			at.y = walk->stair_height(at.z) + 0.006;
			marks[i]->set_global_position(at);
			marks[i]->set_global_basis(Basis(Vector3(0, 1, 0), walk->step_heading(plan.at(i))));
			const Ref<StandardMaterial3D> material = marks[i]->get_material_override();
			material->set_albedo(sides[plan.at(i).side]);
		}
	}
}

void WalkStepMarks::watch(const WalkStepPlan &p_plan) {
	std::vector<WalkStepPlan::Step> now;
	for (int i = 0; p_plan.size() == MARKS && i < MARKS; i++) {
		now.push_back(p_plan.at(i));
	}
	if (!now.empty() && !previous.empty()) {
		bool same = true, shifted = true;
		for (int i = 0; i < MARKS; i++) {
			same = same && now[i].target == previous[i].target;
			shifted = shifted && (i == MARKS - 1 || (now[i].target.is_equal_approx(previous[i + 1].target) && now[i].side == previous[i + 1].side));
		}
		if (!same) {
			stable = stable && shifted;
			shifts += shifted ? 1 : 0;
		}
	}
	previous = now;
}

// --- the raw source ---

namespace {
constexpr double RAW_HEIGHT = 1.7, RAW_LANE = 2.8, RAW_LIFT_RATE = 1.2; // m, m to the right (past the retargeted one), m/s

int role_bone(const Skeleton3D *p_rig, const String &p_role) { // (a Mixamo rig has a prefix up to a "_", the aim walk's has none)
	for (int bone = 0; bone < p_rig->get_bone_count(); bone++) {
		const String name = p_rig->get_bone_name(bone);
		if (name == p_role || name.ends_with("_" + p_role)) {
			return bone;
		}
	}
	return -1;
}

Quaternion turned_from_rest(const Skeleton3D *p_rig, int p_bone) {
	return (p_rig->get_bone_global_pose(p_bone).basis * p_rig->get_bone_global_rest(p_bone).basis.inverse()).get_rotation_quaternion();
}

template <typename T>
T *first_of(Node *p_root, const char *p_class) {
	const TypedArray<Node> found = p_root->find_children("*", p_class, true, false);
	return found.is_empty() ? nullptr : Object::cast_to<T>(found[0]);
}

void put_label(const Skeleton3D *p_rig, const char *p_text) {
	Node *parent = p_rig != nullptr ? p_rig->get_parent() : nullptr;
	if (parent == nullptr || parent->has_node("ActorLabel")) {
		return;
	}
	Label3D *label = memnew(Label3D);
	label->set_name("ActorLabel");
	label->set_text(p_text);
	label->set_font_size(24);
	label->set_billboard_mode(BaseMaterial3D::BILLBOARD_ENABLED); // (he turns)
	label->set_position(Vector3(0.0, 2.15, 0.0));
	parent->add_child(label);
}
} // namespace

bool WalkRawActor::update(Node3D *p_parent, int p_mode, const Vector3 &p_at, const WalkLabModifier *p_walk, double p_delta) {
	const bool changed = p_mode != built;
	if (changed) {
		built = p_mode;
		clear();
		if (p_mode == WALK_STAIR_UP) {
			build(p_parent, p_mode);
		}
	}
	if (root != nullptr) {
		lift = Math::move_toward(lift, foot_lift(skeleton, p_walk), RAW_LIFT_RATE * p_delta);
		root->set_global_position(p_at + Vector3(RAW_LANE, lift, 0.0));
		player->seek(Math::fposmod(p_walk->phase / Math_TAU, 1.0) * length, true);
		player->advance(0.0);
	}
	show();
	return changed;
}

void WalkRawActor::show() const {
	if (root != nullptr) {
		root->set_visible(shown);
	}
}

void WalkRawActor::clear() {
	if (root != nullptr) {
		root->queue_free();
	}
	root = nullptr;
	skeleton = nullptr;
	player = nullptr;
	roles.clear();
}

void WalkRawActor::build(Node3D *p_parent, int p_mode) {
	root = lab_scene<Node3D>("res://assets/models/mixamo_characters/Y Bot.fbx");
	ERR_FAIL_NULL(root);
	root->set_rotation(Vector3(0.0, Math_PI, 0.0));
	root->set_position(Vector3(RAW_LANE, 0.0, 0.0));
	p_parent->add_child(root);
	skeleton = first_of<Skeleton3D>(root, "Skeleton3D");
	player = first_of<AnimationPlayer>(root, "AnimationPlayer");
	const Ref<Animation> clip = skeleton != nullptr && player != nullptr ? load_clip("res://assets/models/stair_clips/Walking Up The Stairs.fbx") : Ref<Animation>();
	if (clip.is_null()) {
		clear();
		ERR_FAIL_MSG(vformat("Procedural walk lab: no raw source for %s", walk_mode_name(p_mode)));
	}
	double top = 0.0;
	for (int bone = 0; bone < skeleton->get_bone_count(); bone++) {
		top = MAX(top, (double)skeleton->get_bone_global_rest(bone).origin.y);
	}
	root->set_scale(Vector3(1, 1, 1) * (RAW_HEIGHT / top));
	for (const char *role : { "Spine2", "Head", "LeftArm", "LeftForeArm", "LeftHand", "RightArm", "RightForeArm", "RightHand", "LeftUpLeg", "LeftLeg", "LeftFoot", "RightUpLeg", "RightLeg", "RightFoot" }) {
		const int bone = role_bone(skeleton, role);
		if (bone >= 0) {
			roles.push_back({ role, bone });
		}
	}
	length = clip->get_length();
	Ref<AnimationLibrary> library;
	library.instantiate();
	library->add_animation("raw", clip);
	player->add_animation_library("raw", library);
	player->play("raw/raw");
}

// The FBX's clip with its bones renamed to this body's. Of the positions only the hips' are kept, without the way they travel.
Ref<Animation> WalkRawActor::load_clip(const String &p_path) const {
	Node *source = lab_scene(p_path);
	ERR_FAIL_NULL_V(source, Ref<Animation>());
	const AnimationPlayer *from = first_of<AnimationPlayer>(source, "AnimationPlayer");
	const Ref<Animation> clip = from != nullptr && !from->get_animation_list().is_empty() ? Ref<Animation>(from->get_animation(from->get_animation_list()[0])->duplicate()) : Ref<Animation>();
	memdelete(source);
	if (clip.is_null()) {
		return clip;
	}
	for (int track = clip->get_track_count() - 1; track >= 0; track--) {
		const NodePath path = clip->track_get_path(track);
		if (path.get_subname_count() == 0) {
			continue;
		}
		const String bone_name = path.get_subname(0);
		const int bone = role_bone(skeleton, bone_name.substr(bone_name.find("_") + 1));
		const String own = bone >= 0 ? String(skeleton->get_bone_name(bone)) : String();
		const bool position = clip->track_get_type(track) == Animation::TYPE_POSITION_3D;
		if (bone < 0 || (position && !own.ends_with("Hips"))) {
			clip->remove_track(track);
			continue;
		}
		clip->track_set_path(track, NodePath(String(skeleton->get_name()) + ":" + own));
		const int keys = clip->track_get_key_count(track);
		if (position && keys > 1) {
			const Vector3 drift = Vector3(clip->track_get_key_value(track, keys - 1)) - Vector3(clip->track_get_key_value(track, 0));
			for (int key = 0; key < keys; key++) {
				clip->track_set_key_value(track, key, Vector3(clip->track_get_key_value(track, key)) - drift * (clip->track_get_key_time(track, key) / clip->get_length()));
			}
		}
	}
	clip->set_loop_mode(Animation::LOOP_LINEAR);
	return clip;
}

double WalkRawActor::foot_lift(const Skeleton3D *p_rig, const WalkLabModifier *p_walk) {
	double lift = 0.0;
	for (const char *toe : { "LeftToeBase", "RightToeBase" }) { // (the ankle is 10 cm higher: by it the body went up too much)
		const int bone = role_bone(p_rig, toe);
		if (bone >= 0) {
			const Vector3 at = p_rig->get_global_transform().xform(p_rig->get_bone_global_pose(bone).origin);
			lift = MAX(lift, p_walk->stair_height(at.z) - at.y);
		}
	}
	return lift;
}

std::map<StringName, double> WalkRawActor::compare(const Skeleton3D *p_target) const {
	std::map<StringName, double> out;
	for (const auto &role : roles) {
		const int bone = walk_bone(p_target, role.first);
		if (bone >= 0) {
			out[role.first] = lab_degrees_between(turned_from_rest(skeleton, role.second), turned_from_rest(p_target, bone));
		}
	}
	return out;
}

void WalkRawActor::label(const Skeleton3D *p_reference, const Skeleton3D *p_made) const {
	put_label(p_reference, "RETARGETED");
	put_label(p_made, "PROCEDURAL");
	put_label(skeleton, "RAW");
}

String WalkRawActor::summary(const Skeleton3D *p_reference, const Skeleton3D *p_made, const WalkLabModifier *p_walk) const {
	if (root == nullptr || !shown) {
		return String();
	}
	const std::map<StringName, double> source = compare(p_reference), made = compare(p_made);
	double total = 0.0, most = 0.0;
	String worst;
	for (const auto &role : source) {
		total += role.second;
		if (role.second > most) {
			most = role.second;
			worst = role.first;
		}
	}
	String text = vformat("\nraw vs retarget: mean %.1f deg, worst %s %.1f deg", total / MAX((size_t)1, source.size()), worst, most);
	const auto row = [&](const char *p_name, const Skeleton3D *p_rig, const std::map<StringName, double> *p_off, bool p_treads) {
		PackedStringArray feet;
		for (int side = 0; side < 2; side++) {
			const auto height = [&](int p_joint, double &r_z) { // (the made one from its modifier: its skeleton gives the pose before it)
				const int index = side * 4 + p_joint, bone = role_bone(p_rig, WALK_JOINT_NAMES[index]);
				const Vector3 at = p_treads ? p_walk->joints[index] : bone < 0 ? Vector3() : p_rig->get_global_transform().xform(p_rig->get_bone_global_pose(bone).origin);
				r_z = at.z;
				return (double)at.y;
			};
			double z, unused;
			const double ankle = height(WALK_ANKLE, z), toe = height(WALK_TOE, unused), tread = p_treads ? p_walk->stair_height(z) : 0.0;
			const auto off = p_off != nullptr ? p_off->find(WALK_JOINT_NAMES[side * 4 + WALK_ANKLE]) : std::map<StringName, double>::const_iterator();
			feet.push_back(vformat("%s a%.3f t%.3f tread%.3f gap%+.3f d%.0f", side == 0 ? "L" : "R", ankle, toe, tread, toe - tread, p_off != nullptr && off != p_off->end() ? off->second : 0.0));
		}
		text += vformat("\nfoot %-11s %s", p_name, String(" | ").join(feet));
	};
	row("raw", skeleton, nullptr, false);
	row("retargeted", p_reference, &source, false);
	row("procedural", p_made, &made, true);
	return text;
}

// --- the metrics ---

void WalkMetrics::start(int p_mode) {
	close();
	mode = p_mode;
	written = 0;
	last_tick = -1;
	any = false;
	previous_made.clear();
	previous_source.clear();
	const String path = vformat("user://procedural_walk_metrics_%s.jsonl", mode == WALK_ORIGINAL ? "original" : walk_mode_name(mode));
	file = FileAccess::open(path, FileAccess::WRITE);
	ERR_FAIL_COND_MSG(file.is_null(), "Procedural walk lab: could not open " + path);
}

void WalkMetrics::close() {
	if (file.is_valid()) {
		file->close();
		file.unref();
	}
}

void WalkMetrics::observe(int p_frame, bool p_moving, double p_root_z, const WalkLabModifier *p_walk, const Skeleton3D *p_made, const Skeleton3D *p_source) {
	const int64_t tick = Engine::get_singleton()->get_physics_frames();
	const size_t bones = p_made->get_bone_count();
	if (tick == last_tick || p_walk->poses.size() != bones) {
		return;
	}
	last_tick = tick;
	any = true;
	pose = step = Worst();
	source_step = 0.0;
	std::vector<Transform3D> source = p_source != nullptr ? walk_global_poses(p_source) : std::vector<Transform3D>();
	const auto between = [](const Transform3D &a, const Transform3D &b) { return lab_degrees_between(a.basis.get_rotation_quaternion(), b.basis.get_rotation_quaternion()); };
	Dictionary joints;
	for (size_t bone = 0; bone < bones; bone++) {
		const String name = p_made->get_bone_name(bone);
		const double off = source.empty() ? 0.0 : between(p_walk->poses[bone], source[bone]);
		const double made_step = previous_made.empty() ? 0.0 : between(p_walk->poses[bone], previous_made[bone]);
		const double clip_step = source.empty() || previous_source.empty() ? 0.0 : between(source[bone], previous_source[bone]);
		pose = off > pose.degrees ? Worst{ off, name } : pose;
		step = made_step > step.degrees ? Worst{ made_step, name } : step;
		source_step = MAX(source_step, clip_step);
		Dictionary joint;
		joint["pose_deg"] = Math::snapped(off, 0.01);
		joint["procedural_step_deg"] = Math::snapped(made_step, 0.01);
		joint["reference_step_deg"] = Math::snapped(clip_step, 0.01);
		joints[name] = joint;
	}
	previous_made = p_walk->poses;
	previous_source = source;
	if (file.is_null()) {
		return;
	}
	Dictionary out, flex, error;
	for (int side = 0; side < 2; side++) {
		flex[WALK_SIDES[side]] = p_walk->seen[side].knee_flex;
		error[WALK_SIDES[side]] = p_walk->seen[side].target_error;
	}
	out["frame"] = p_frame;
	out["phase"] = Math::snapped(p_walk->phase, 0.0001);
	out["mode"] = mode == WALK_ORIGINAL ? "original" : walk_mode_name(mode);
	out["moving"] = p_moving;
	out["root_z"] = Math::snapped(p_root_z, 0.0001);
	out["worst_pose_deg"] = pose.degrees;
	out["worst_pose_joint"] = pose.joint;
	out["worst_procedural_step_deg"] = step.degrees;
	out["worst_procedural_step_joint"] = step.joint;
	out["worst_reference_step_deg"] = source_step;
	out["joints"] = joints;
	out["knee_flex"] = flex;
	out["ankle_target_error"] = error;
	file->store_line(JSON::stringify(out));
	if (++written == 240) {
		close();
	}
}

// --- the trace of a course ---

namespace {
const char *const TRACE_PATH = "user://procedural_walk_course.jsonl";
constexpr int TRACE_FRAMES = 1800;

Array rounded(const Vector3 &p_value) {
	return Array::make(Math::snapped((double)p_value.x, 0.0001), Math::snapped((double)p_value.y, 0.0001), Math::snapped((double)p_value.z, 0.0001));
}

const char *course_section(double p_distance) {
	return p_distance < 0.0 ? "approach" : p_distance < WalkCourse::RUN ? "up" : p_distance < WalkCourse::RUN + WalkCourse::TOP ? "top" : p_distance < WalkCourse::RUN * 2.0 + WalkCourse::TOP ? "down" : "exit";
}
} // namespace

void WalkTrace::begin() {
	writer = std::make_unique<FootIkTraceWriter>(TRACE_PATH, TRACE_FRAMES);
	last_tick = -1;
	frame = 0;
	finished = false;
	last = State();
	pending = Dictionary();
	UtilityFunctions::print("[PROCEDURAL_TRACE] ", ProjectSettings::get_singleton()->globalize_path(TRACE_PATH));
}

void WalkTrace::flush() {
	if (!pending.is_empty()) {
		writer->capture(JSON::stringify(pending));
		frame++;
		last = next;
		pending = Dictionary();
	}
}

void WalkTrace::capture(const Node3D *p_character, const WalkLabModifier *p_walk) {
	const WalkCourse *course = p_walk->course;
	if (course == nullptr || finished || frame >= TRACE_FRAMES) {
		return;
	}
	if (last_tick != p_walk->pose_frame) {
		flush();
		last_tick = p_walk->pose_frame;
		if (course->is_finished(last.root.z)) {
			finished = true;
			return;
		}
	}
	const bool first = frame == 0;
	next = last;
	next.root = p_character->get_global_position();
	const double distance = course->start_z - next.root.z;
	next.section = course_section(distance);
	Array events;
	if (next.section != last.section) {
		events.push_back("section:" + next.section);
	}
	Dictionary deltas, rotations, feet;
	String worst;
	double most = 0.0;
	for (int i = 0; i < WALK_JOINTS; i++) {
		const String name = WALK_JOINT_NAMES[i];
		const Quaternion turn = p_walk->joint_rotations[i];
		next.rotations[i] = turn;
		rotations[name] = Array::make(Math::snapped((double)turn.x, 0.00001), Math::snapped((double)turn.y, 0.00001), Math::snapped((double)turn.z, 0.00001), Math::snapped((double)turn.w, 0.00001));
		if (!first) {
			const double degrees = lab_degrees_between(last.rotations[i], turn);
			deltas[name] = Math::snapped(degrees, 0.01);
			if (degrees > most) {
				most = degrees;
				worst = name;
			}
		}
	}
	const bool flat = walk_is_flat(p_walk->mode);
	for (int side = 0; side < 2; side++) {
		String name = String(WALK_SIDES[side]).to_lower();
		const Vector3 *leg = p_walk->joints + side * 4;
		const WalkLabModifier::Side &seen = p_walk->seen[side];
		const bool planted = p_walk->has_plant(side);
		const bool contact = next.contacts[side] = flat || p_walk->mode == WALK_STAIR_DOWN ? seen.contact >= 0.8 : planted;
		const std::optional<Vector3> target = flat ? p_walk->source_contact(side) : planted ? std::optional<Vector3>(p_walk->plant(side)) : std::nullopt;
		if (!first && last.contacts[side] != contact) {
			events.push_back(name + String(contact ? ":plant" : ":release"));
		}
		if (target && last.targets[side] && last.targets[side]->distance_to(*target) > 0.05) {
			events.push_back(name + ":target_changed");
		}
		next.targets[side] = target ? target : last.targets[side];
		Dictionary foot;
		foot["source_knee"] = rounded(seen.source_knee);
		foot["hip"] = rounded(leg[WALK_HIP]);
		foot["knee"] = rounded(leg[WALK_KNEE]);
		foot["ankle"] = rounded(leg[WALK_ANKLE]);
		foot["toe"] = rounded(leg[WALK_TOE]);
		foot["target"] = target ? Variant(rounded(*target)) : Variant();
		foot["contact"] = contact;
		foot["plant"] = planted;
		foot["contact_weight"] = Math::snapped(seen.contact, 0.001);
		foot["target_error"] = Math::snapped(seen.target_error, 0.0001);
		foot["shoe_corrections"] = seen.shoe_corrections;
		foot["shoe_required_y"] = Math::snapped(seen.shoe_required, 0.0001);
		foot["knee_flex_deg"] = Math::snapped(seen.knee_flex, 0.01);
		foot["ankle_support"] = Math::snapped(course->support_height(leg[WALK_ANKLE].z), 0.0001);
		foot["toe_support"] = Math::snapped(course->support_height(leg[WALK_TOE].z), 0.0001);
		feet[name] = foot;
	}
	pending = Dictionary();
	pending["frame"] = frame;
	pending["physics_frame"] = p_walk->pose_frame;
	pending["mode"] = walk_mode_name(p_walk->mode);
	pending["phase"] = Math::snapped(Math::fposmod(p_walk->phase / Math_TAU, 1.0), 0.0001);
	pending["root"] = rounded(next.root);
	pending["root_delta"] = first ? Variant() : Variant(rounded(next.root - last.root));
	pending["pose_root"] = rounded(p_walk->root);
	pending["reference_hips_y"] = Math::snapped(p_walk->reference_hips, 0.0001);
	pending["floor_clearance"] = Math::snapped(p_walk->floor_clearance, 0.0001);
	pending["pelvis_drop"] = Math::snapped(p_walk->pelvis_drop, 0.0001);
	pending["course_distance"] = Math::snapped(distance, 0.0001);
	pending["section"] = next.section;
	pending["worst_joint"] = worst;
	pending["worst_joint_deg"] = Math::snapped(most, 0.01);
	pending["joint_delta_deg"] = deltas;
	pending["joint_rotations"] = rotations;
	pending["feet"] = feet;
	pending["events"] = events;
}

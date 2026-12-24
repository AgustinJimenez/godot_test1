#include "lab_walk_bank_native.h"

#include "lab_check_native.h"
#include "lab_stage_native.h"
#include "lab_walk_clips_native.h"

#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/skin.hpp>
#include <godot_cpp/classes/skin_reference.hpp>

namespace godot {

const char *const WALK_SIDES[2] = { "Left", "Right" };

namespace {
constexpr double SHOE_GAP = 0.006; // m the shoe is kept off the floor
constexpr double SPRINT_SPREAD = 0.025; // s
constexpr double HEEL_ROOM = 0.024; // m more behind it on the way down: it comes down past the riser it leaves
constexpr double REACH_MARGIN = 0.006; // m of a standing shoe to a riser
constexpr double EDGE = 0.002; // m: the profile is in whole millimetres, a riser is exact
constexpr double LIFT_STEP = 0.008; // m the lift of the hips may change from one phase to the next (a sprint goes through several in a frame)
constexpr double TOUCHING = 0.04; // m: a sole lower than this is on the ground
constexpr double TOE_REACH = 0.245, LONG_TOE_REACH = 0.26, HEEL_REACH = 0.13; // m of the shoe ahead of the ankle and behind it
constexpr double UP_HEEL = 0.10, LONG_UP_HEEL = 0.075, DOWN_TOE = 0.15;

const struct {
	const char *name, *label;
} MODES[WALK_MODES] = { { "", "Original procedural walk" }, { "walk", "Walk (UAL)" }, { "walk_aim", "Walk (aim)" }, { "sprint", "Sprint (UAL)" }, { "crouch", "Crouch walk (UAL)" }, { "stair_up", "Stair up (Mixamo)" },
	{ "stair_down", "Stair down (Mixamo)" } };

struct Place { // between two of the samples
	int before, after;
	double weight, at;
	explicit Place(double p_phase) {
		at = Math::fposmod(p_phase / Math_TAU, 1.0) * WalkBank::SAMPLES;
		before = (int)Math::floor(at) % WalkBank::SAMPLES;
		after = (before + 1) % WalkBank::SAMPLES;
		weight = at - Math::floor(at);
	}
};

template <typename T>
T between(const std::vector<std::array<T, 2>> &p_samples, double p_phase, int p_side) {
	if (p_samples.empty()) {
		return T();
	}
	const Place place(p_phase);
	return p_samples[place.before][p_side] + (p_samples[place.after][p_side] - p_samples[place.before][p_side]) * place.weight;
}

template <typename T>
T *find(Node *p_root, const char *p_name) {
	return Object::cast_to<T>(p_root->find_child(p_name, true, false));
}

// With the blend shapes that are on (the human's height, weight and muscle).
PackedVector3Array shown_vertices(const MeshInstance3D *p_mesh, int p_surface, PackedVector3Array p_vertices) {
	const Ref<ArrayMesh> mesh = p_mesh->get_mesh();
	if (mesh.is_null() || mesh->get_blend_shape_count() == 0) {
		return p_vertices;
	}
	const PackedVector3Array plain = p_vertices;
	const bool normalized = mesh->get_blend_shape_mode() == Mesh::BLEND_SHAPE_MODE_NORMALIZED; // (whole positions, not moves)
	Array shapes;
	for (int shape = 0; shape < mesh->get_blend_shape_count(); shape++) {
		const float weight = p_mesh->get_blend_shape_value(shape);
		if (weight == 0.0f) {
			continue;
		}
		shapes = shapes.is_empty() ? Array(mesh->surface_get_blend_shape_arrays(p_surface)) : shapes;
		const PackedVector3Array to = Array(shapes[shape])[Mesh::ARRAY_VERTEX];
		for (int64_t v = 0; v < MIN(to.size(), p_vertices.size()); v++) {
			p_vertices.set(v, p_vertices[v] + (normalized ? to[v] - plain[v] : to[v]) * weight);
		}
	}
	return p_vertices;
}
} // namespace

const char *walk_mode_name(int p_mode) {
	return MODES[p_mode].name;
}

const char *walk_mode_label(int p_mode) {
	return MODES[p_mode].label;
}

std::vector<Transform3D> walk_global_poses(const Skeleton3D *p_skeleton) {
	std::vector<Transform3D> out;
	for (int bone = 0; bone < p_skeleton->get_bone_count(); bone++) {
		out.push_back(p_skeleton->get_bone_global_pose(bone));
	}
	return out;
}

std::vector<Transform3D> walk_level_poses(const Skeleton3D *p_skeleton) {
	std::vector<Transform3D> out = walk_global_poses(p_skeleton);
	for (const char *side : WALK_SIDES) {
		const int foot = walk_bone(p_skeleton, String(side) + "Foot"), toe = walk_bone(p_skeleton, String(side) + "ToeBase");
		out[foot].basis = p_skeleton->get_bone_global_rest(foot).basis;
		out[toe] = out[foot] * p_skeleton->get_bone_pose(toe);
	}
	return out;
}

// --- the shoes ---

void WalkShoes::prepare(Node3D *p_character, const Skeleton3D *p_skeleton) {
	parts.clear();
	vertex_count = 0;
	const TypedArray<Node> meshes = p_character->find_children("*", "MeshInstance3D", true, false);
	for (int64_t i = 0; i < meshes.size(); i++) {
		const MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(meshes[i]);
		if (!mesh->is_visible() || mesh->get_mesh().is_null() || mesh->get_skin_reference().is_null() || mesh->get_skin_reference()->get_skin().is_null()) {
			continue;
		}
		const Ref<Skin> skin = mesh->get_skin_reference()->get_skin();
		Part part;
		for (int bind = 0; bind < skin->get_bind_count(); bind++) {
			const int direct = skin->get_bind_bone(bind), bone = direct >= 0 ? direct : p_skeleton->find_bone(skin->get_bind_name(bind));
			const String name = bone >= 0 ? walk_bone_name(p_skeleton, bone) : String();
			part.binds.push_back({ bone, name.begins_with("Left") ? 0 : name.begins_with("Right") ? 1 : -1, name.contains("Foot") || name.contains("Toe"), skin->get_bind_pose(bind) });
		}
		for (int surface = 0; surface < mesh->get_mesh()->get_surface_count(); surface++) {
			const Array arrays = mesh->get_mesh()->surface_get_arrays(surface);
			const PackedVector3Array vertices = shown_vertices(mesh, surface, arrays[Mesh::ARRAY_VERTEX]);
			const PackedInt32Array bones = arrays[Mesh::ARRAY_BONES];
			const PackedFloat32Array weights = arrays[Mesh::ARRAY_WEIGHTS];
			if (vertices.is_empty() || bones.is_empty() || weights.is_empty()) {
				continue;
			}
			const int64_t each = bones.size() / vertices.size();
			for (int64_t v = 0; v < vertices.size(); v++) {
				Point point = { vertices[v], 0, {} };
				double of_side[2] = { 0.0, 0.0 };
				for (int64_t slot = v * each; slot < (v + 1) * each; slot++) {
					const int bind = bones[slot];
					if (bind < 0 || bind >= (int)part.binds.size()) {
						continue;
					}
					if (weights[slot] > 0.0f) {
						point.influences.push_back({ bind, weights[slot] });
					}
					if (part.binds[bind].foot && part.binds[bind].side >= 0) {
						of_side[part.binds[bind].side] += weights[slot];
					}
				}
				point.side = of_side[0] >= of_side[1] ? 0 : 1;
				if (of_side[point.side] >= 0.5) {
					part.points.push_back(point);
				}
			}
		}
		vertex_count += part.points.size();
		parts.push_back(part);
	}
}

std::array<double, 2> WalkShoes::sample(const Skeleton3D *p_skeleton, const std::vector<Transform3D> &p_poses, const GroundHeight &p_ground, const Vector3 *p_ankles) {
	std::array<double, 2> least = { INFINITY, INFINITY };
	for (int side = 0; side < 2; side++) {
		lowest[side] = Vector3();
		profile[side].clear();
	}
	const Transform3D world = p_skeleton->get_global_transform();
	for (const Part &part : parts) {
		std::vector<Transform3D> moved;
		for (const Bind &bind : part.binds) {
			moved.push_back(bind.bone >= 0 ? world * p_poses[bind.bone] * bind.inverse_rest : Transform3D());
		}
		for (const Point &point : part.points) {
			Vector3 at;
			double total = 0.0;
			for (const Influence &influence : point.influences) {
				at += moved[influence.bind].xform(point.at) * influence.weight;
				total += influence.weight;
			}
			at /= total; // (over 0: only points with half their weight in a foot are kept)
			if (p_ankles != nullptr) {
				const Vector3 ankle = p_ankles[point.side];
				const double drop = ankle.y - at.y;
				const auto added = profile[point.side].emplace((int)Math::round((double)(at.z - ankle.z) * 1000.0), drop);
				added.first->second = MAX(added.first->second, drop);
			}
			const double height = p_ground ? at.y - p_ground(at.z) : (double)at.y;
			if (height < least[point.side]) {
				least[point.side] = height;
				lowest[point.side] = at;
			}
		}
	}
	return least;
}

// --- the clips ---

bool WalkBank::build(Node *p_parent, const WalkBody &p_body, const Skeleton3D *p_target) {
	Node3D *target = p_body.make(false); // (a body of its own: the retargeter poses its target, and the walk's own skeleton would keep that as its idle)
	target->set_visible(false);
	p_parent->add_child(target);
	Skeleton3D *skeleton = find<Skeleton3D>(target, "Skeleton3D");
	modes[WALK_AIM].clip = p_body.aim_walk(skeleton);
	modes[WALK_UAL].clip = p_body.from_ual("Walk", skeleton);
	modes[WALK_SPRINT].clip = p_body.from_ual("Sprint", skeleton);
	walk_smooth_legs(modes[WALK_SPRINT].clip, skeleton, SPRINT_SPREAD);
	modes[WALK_CROUCH].clip = p_body.from_ual("Crouch_Fwd", skeleton);
	modes[WALK_STAIR_UP].clip = p_body.stair_clip(true, skeleton);
	modes[WALK_STAIR_DOWN].clip = p_body.stair_clip(false, skeleton);
	target->queue_free();
	for (int mode = WALK_UAL; mode < WALK_MODES; mode++) {
		ERR_FAIL_COND_V_MSG(modes[mode].clip.is_null(), false, vformat("Procedural walk lab: missing reference clip %s", walk_mode_name(mode)));
		modes[mode].clip->set_loop_mode(Animation::LOOP_LINEAR);
	}
	return sample_clips(p_parent, p_body, p_target->get_bone_count());
}

bool WalkBank::sample_clips(Node *p_parent, const WalkBody &p_body, int p_bones) {
	Node3D *root = p_body.make(false);
	root->set_name("ReferenceSampler");
	root->set_visible(false);
	p_parent->add_child(root);
	Skeleton3D *skeleton = find<Skeleton3D>(root, "Skeleton3D");
	AnimationPlayer *player = find<AnimationPlayer>(root, "AnimationPlayer");
	if (skeleton == nullptr || player == nullptr || skeleton->get_bone_count() != p_bones) {
		ERR_PRINT("Procedural walk lab: reference sampler skeleton mismatch");
		root->queue_free();
		return false;
	}
	player->stop();
	player->set_root_node(player->get_path_to(skeleton->get_parent()));
	WalkShoes shoes;
	shoes.prepare(root, skeleton);
	Ref<AnimationLibrary> library;
	library.instantiate();
	for (int mode = WALK_UAL; mode < WALK_MODES; mode++) {
		library->add_animation(walk_mode_name(mode), modes[mode].clip);
	}
	player->add_animation_library("references", library);
	store_idle_shoe(player, skeleton, shoes);
	const int hips[2] = { walk_bone(skeleton, "LeftUpLeg"), walk_bone(skeleton, "RightUpLeg") };
	const int feet[2] = { walk_bone(skeleton, "LeftFoot"), walk_bone(skeleton, "RightFoot") };
	for (int index = WALK_UAL; index < WALK_MODES; index++) {
		Mode &mode = modes[index];
		std::vector<std::array<Vector3, 2>> ankles;
		player->stop();
		skeleton->reset_bone_poses();
		player->play(String("references/") + walk_mode_name(index));
		for (int sample = 0; sample < SAMPLES; sample++) {
			player->seek(mode.clip->get_length() * (double)sample / SAMPLES, true);
			player->advance(0.0);
			std::vector<Transform3D> local;
			for (int bone = 0; bone < p_bones; bone++) {
				local.push_back(skeleton->get_bone_pose(bone));
			}
			mode.poses.push_back(local);
			const std::vector<Transform3D> global = walk_global_poses(skeleton);
			const std::array<Vector3, 2> ankle = { global[feet[0]].origin, global[feet[1]].origin };
			const Transform3D world = skeleton->get_global_transform();
			const Vector3 in_world[2] = { world.xform(ankle[0]), world.xform(ankle[1]) };
			const std::array<double, 2> low = shoes.sample(skeleton, global, GroundHeight(), in_world);
			ankles.push_back(ankle);
			mode.ankles.push_back(ankle);
			mode.hips.push_back({ global[hips[0]].origin, global[hips[1]].origin });
			mode.feet.push_back({ global[feet[0]].basis.get_rotation_quaternion(), global[feet[1]].basis.get_rotation_quaternion() });
			mode.low.push_back(low);
			mode.drop.push_back({ ankle[0].y - low[0], ankle[1].y - low[1] });
			mode.profiles.push_back({ shoes.profile[0], shoes.profile[1] });
		}
		// The least lift that clears the shoes and never jumps: one sharp dip of a foot must not move the whole body in one frame.
		for (int sample = 0; sample < SAMPLES; sample++) {
			double lift = 0.0;
			for (int other = 0; other < SAMPLES; other++) {
				const int apart = Math::abs(sample - other);
				lift = MAX(lift, SHOE_GAP - MIN(mode.low[other][0], mode.low[other][1]) - LIFT_STEP * MIN(apart, SAMPLES - apart));
			}
			mode.lift.push_back(lift);
		}
		if (index != WALK_STAIR_UP) {
			mode.travel = stance_travel(mode, ankles);
			store_contacts(mode, ankles);
		}
		store_reach(index);
	}
	double sprint = 0.0; // (its feet are on the ground too briefly to count samples: by how far they go from touchdown to toe-off)
	for (const Contact &contact : modes[WALK_SPRINT].contacts) {
		const double lasts = Math::fposmod(contact.toe_off - contact.touchdown, 1.0);
		ERR_FAIL_COND_V_MSG(lasts < 0.01, true, "Procedural walk lab: Sprint contact interval is too short");
		sprint += (double)(contact.touchdown_ankle.z - contact.toe_off_ankle.z) / lasts;
	}
	modes[WALK_SPRINT].travel = sprint / 2.0;
	root->queue_free();
	return true;
}

void WalkBank::store_idle_shoe(AnimationPlayer *p_player, Skeleton3D *p_skeleton, WalkShoes &r_shoes) {
	p_player->stop();
	p_skeleton->reset_bone_poses();
	p_player->play(WALK_IDLE);
	p_player->seek(0.0, true);
	p_player->advance(0.0);
	const std::vector<Transform3D> global = walk_level_poses(p_skeleton); // (as WalkLab::stand_level)
	Vector3 ankles[2];
	for (int side = 0; side < 2; side++) {
		ankles[side] = p_skeleton->get_global_transform().xform(global[walk_bone(p_skeleton, String(WALK_SIDES[side]) + "Foot")].origin);
	}
	const std::array<double, 2> low = r_shoes.sample(p_skeleton, global, GroundHeight(), ankles);
	modes[WALK_ORIGINAL].profiles.assign(SAMPLES, { r_shoes.profile[0], r_shoes.profile[1] });
	store_reach(WALK_ORIGINAL);
	modes[WALK_ORIGINAL].drop.assign(SAMPLES, { ankles[0].y - low[0], ankles[1].y - low[1] });
}

void WalkBank::store_reach(int p_mode) {
	constexpr double MADE_SWING = 0.4; // (WalkLabModifier::SWING)
	Mode &mode = modes[p_mode];
	for (int sample = 0; sample < SAMPLES; sample++) {
		for (int side = 0; side < 2; side++) {
			const double at = (double)sample / SAMPLES;
			const Contact &contact = mode.contacts[side];
			const bool stands = walk_is_flat(p_mode) ? Math::fposmod(at - contact.touchdown, 1.0) <= Math::fposmod(contact.toe_off - contact.touchdown, 1.0) : Math::fposmod(at + side * 0.5, 1.0) >= MADE_SWING;
			const ShoeProfile &shoe = mode.profiles[sample][side];
			if (stands && !shoe.empty()) {
				mode.toe_reach = MAX(mode.toe_reach, shoe.rbegin()->first * 0.001 + REACH_MARGIN);
				mode.heel_reach = MAX(mode.heel_reach, REACH_MARGIN - shoe.begin()->first * 0.001);
			}
		}
	}
}

// A foot touches down where it is furthest ahead and leaves where it is furthest back.
void WalkBank::store_contacts(Mode &r_mode, const std::vector<std::array<Vector3, 2>> &p_ankles) const {
	for (int side = 0; side < 2; side++) {
		int touchdown = 0, toe_off = 0;
		for (int sample = 1; sample < SAMPLES; sample++) {
			touchdown = p_ankles[sample][side].z > p_ankles[touchdown][side].z ? sample : touchdown;
			toe_off = p_ankles[sample][side].z < p_ankles[toe_off][side].z ? sample : toe_off;
		}
		r_mode.contacts[side] = { (double)touchdown / SAMPLES, (double)toe_off / SAMPLES, p_ankles[touchdown][side], p_ankles[toe_off][side] };
	}
}

// How far the body goes in a cycle: how fast a planted foot goes back, over the whole cycle (the time in the air too).
double WalkBank::stance_travel(const Mode &p_mode, const std::vector<std::array<Vector3, 2>> &p_ankles) const {
	double sum = 0.0;
	int count = 0;
	for (int side = 0; side < 2; side++) {
		for (int sample = 0; sample < SAMPLES; sample++) {
			const int next = (sample + 1) % SAMPLES;
			const double step = (double)p_ankles[sample][side].z - (double)p_ankles[next][side].z;
			if (p_mode.low[sample][side] + p_mode.lift[sample] < TOUCHING && p_mode.low[next][side] + p_mode.lift[next] < TOUCHING && step > 0.0) {
				sum += step;
				count++;
			}
		}
	}
	ERR_FAIL_COND_V_MSG(count == 0, 0.0, "Procedural walk lab: no planted backward foot travel in flat clip");
	return sum / count * SAMPLES;
}

double WalkBank::sole_height(int p_mode, double p_phase, int p_side) const {
	return shoe_low(p_mode, p_phase, p_side) + floor_clearance(p_mode, p_phase);
}

// How much the foot is held where it landed: in and out over a short ramp. A sprint's feet leave the ground early, so there the height of the sole counts as well, now and in the next phases.
double WalkBank::contact_weight(int p_mode, int p_side, double p_cycle) const {
	const Contact &contact = modes[p_mode].contacts[p_side];
	const double lasts = Math::fposmod(contact.toe_off - contact.touchdown, 1.0), progress = Math::fposmod(p_cycle - contact.touchdown, 1.0);
	if (progress > lasts || lasts < 0.01) {
		return 0.0;
	}
	const double ramp = MIN(0.08, lasts * 0.2);
	const double weight = MIN(Math::smoothstep(0.0, ramp, progress), Math::smoothstep(0.0, ramp, lasts - progress));
	if (p_mode != WALK_SPRINT) {
		return weight;
	}
	const auto sole_after = [&](int p_samples) { return sole_height(p_mode, Math::fposmod(p_cycle + (double)p_samples / SAMPLES, 1.0) * Math_TAU, p_side); };
	const double sole = sole_height(p_mode, p_cycle * Math_TAU, p_side);
	if (sole >= TOUCHING) {
		return sole_after(1) < sole ? weight * (1.0 - Math::smoothstep(0.015, 0.12, sole)) : 0.0;
	}
	double until_air = 0.133333;
	for (int ahead = 1; ahead < 17; ahead++) {
		if (sole_after(ahead) >= TOUCHING) {
			until_air = (double)ahead / SAMPLES;
			break;
		}
	}
	return weight * (1.0 - Math::smoothstep(0.03, 0.04, sole)) * Math::smoothstep(0.0, 0.12, until_air);
}

std::vector<Transform3D> WalkBank::sample_pose(int p_mode, double p_phase) const {
	std::vector<Transform3D> out;
	const auto &poses = modes[p_mode].poses;
	if (!poses.empty()) {
		const Place place(p_phase);
		for (size_t bone = 0; bone < poses[0].size(); bone++) {
			out.push_back(poses[place.before][bone].interpolate_with(poses[place.after][bone], place.weight));
		}
	}
	return out;
}

Vector3 WalkBank::ankle(int p_mode, double p_phase, int p_side) const {
	return between(modes[p_mode].ankles, p_phase, p_side);
}

Vector3 WalkBank::hip(int p_mode, double p_phase, int p_side) const {
	return between(modes[p_mode].hips, p_phase, p_side);
}

Basis WalkBank::foot_basis(int p_mode, double p_phase, int p_side) const {
	const auto &feet = modes[p_mode].feet;
	if (feet.empty()) {
		return Basis();
	}
	const Place place(p_phase);
	return Basis(feet[place.before][p_side].slerp(feet[place.after][p_side], place.weight));
}

double WalkBank::shoe_low(int p_mode, double p_phase, int p_side) const {
	return between(modes[p_mode].low, p_phase, p_side);
}

double WalkBank::shoe_drop(int p_mode, double p_phase, int p_side) const {
	return between(modes[p_mode].drop, p_phase, p_side);
}

double WalkBank::floor_clearance(int p_mode, double p_phase) const {
	const std::vector<double> &lift = modes[p_mode].lift;
	if (lift.empty()) {
		return 0.0;
	}
	const Place place(p_phase);
	return Math::lerp(lift[place.before], lift[place.after], place.weight);
}

double WalkBank::shoe_clearance_ankle(int p_mode, double p_phase, int p_side, double p_ankle_z, const GroundHeight &p_ground) const {
	const auto &profiles = modes[p_mode].profiles;
	if (profiles.empty()) {
		return p_ground(p_ankle_z) + shoe_drop(p_mode, p_phase, p_side);
	}
	// The walk's toe can be low between two samples when the nearer one has it up already: both count. For the others the nearest only, or their shoes hover over the edge of a tread.
	const Place place(p_phase);
	const int nearest = (int)Math::round(place.at) % SAMPLES;
	double required = -INFINITY;
	for (const int sample : { p_mode == WALK_UAL ? place.before : nearest, p_mode == WALK_UAL ? place.after : nearest }) {
		for (const auto &point : profiles[sample][p_side]) {
			const double at = p_ankle_z - point.first * 0.001;
			required = MAX(required, MAX(p_ground(at - EDGE), p_ground(at + EDGE)) + point.second);
		}
	}
	return required;
}

// --- the course ---

double WalkCourse::support_height(double p_z) const {
	const double distance = start_z - p_z;
	if (distance < 0.0 || distance >= RUN * 2.0 + TOP) {
		return 0.0;
	}
	if (distance < RUN) {
		return CLAMP((int)Math::floor(distance / DEPTH) + 1, 1, STEPS) * HEIGHT;
	}
	return distance < RUN + TOP ? STEPS * HEIGHT : MAX(0, STEPS - (int)Math::floor((distance - RUN - TOP) / DEPTH) - 1) * HEIGHT;
}

double WalkCourse::root_height(double p_z) const {
	constexpr double LEAD = 0.25; // m: the body starts down before the landing ends, or the first shoe hangs over the lower tread at the end of a straight leg
	double distance = start_z - p_z;
	if (distance > RUN + TOP - LEAD) {
		const double t = CLAMP((distance - RUN - TOP + LEAD) / LEAD, 0.0, 1.0);
		distance += LEAD * t * t * (3.0 - 2.0 * t);
	}
	if (distance <= 0.0 || distance >= RUN * 2.0 + TOP) {
		return 0.0;
	}
	return (distance < RUN ? distance / RUN : distance < RUN + TOP ? 1.0 : 1.0 - (distance - RUN - TOP) / RUN) * STEPS * HEIGHT;
}

Vector3 WalkCourse::safe_ankle(Vector3 p_target, bool p_long_toe, double p_toe_reach, double p_heel_reach) const {
	const double distance = start_z - p_target.z;
	const bool up = distance >= 0.0 && distance < RUN, down = distance >= RUN + TOP && distance < RUN * 2.0 + TOP;
	if (up || down) {
		const double from = down ? RUN + TOP : 0.0;
		const double rear = start_z - (from + Math::floor((distance - from) / DEPTH) * DEPTH), front = rear - DEPTH;
		const double least = front + (down ? DOWN_TOE : MAX(p_toe_reach, p_long_toe ? LONG_TOE_REACH : TOE_REACH));
		p_target.z = CLAMP((double)p_target.z, least, MAX(least, rear - (down ? MAX(p_heel_reach + HEEL_ROOM, HEEL_REACH) : p_long_toe ? LONG_UP_HEEL : UP_HEEL)));
	}
	return p_target;
}

void WalkCourse::build(Node3D *p_stage) const {
	walk_clear(p_stage);
	const Color grey(0.35, 0.38, 0.42);
	for (const double lane : { 0.0, 1.4, 2.8 }) {
		for (int step = 0; step < STEPS; step++) {
			walk_step_box(p_stage, lane, start_z - (step + 0.5) * DEPTH, DEPTH, (step + 1) * HEIGHT, grey);
			walk_step_box(p_stage, lane, start_z - RUN - TOP - (step + 0.5) * DEPTH, DEPTH, (STEPS - step - 1) * HEIGHT, grey);
		}
		walk_step_box(p_stage, lane, start_z - RUN - TOP * 0.5, TOP, STEPS * HEIGHT, grey);
	}
}

void walk_step_box(Node3D *p_stage, double p_lane, double p_z, double p_depth, double p_height, const Color &p_color) {
	lab_box_mesh(p_stage, Vector3(1.2, MAX(p_height, 0.01), p_depth), Vector3(p_lane, p_height * 0.5, p_z), lab_paint(p_color));
}

void walk_clear(Node *p_stage) {
	while (p_stage->get_child_count() > 0) {
		Node *child = p_stage->get_child(0);
		p_stage->remove_child(child);
		memdelete(child);
	}
}

} // namespace godot

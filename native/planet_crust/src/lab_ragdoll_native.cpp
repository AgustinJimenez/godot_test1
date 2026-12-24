#include "lab_ragdoll_native.h"

#include "game_items_native.h"
#include "lab_station_native.h"

#include <godot_cpp/classes/animation_mixer.hpp>
#include <godot_cpp/classes/capsule_shape3d.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/geometry3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/physical_bone3d.hpp>
#include <godot_cpp/classes/physical_bone_simulator3d.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
const Vector3 UP(0, 1, 0);

PhysicalBone3D *bone_body(const Dictionary &p_bodies, const char *p_name) {
	return Object::cast_to<PhysicalBone3D>(p_bodies.get(p_name, Variant()));
}
} // namespace

PhysicalBone3D *RagdollCheck::body(const char *p_name) const {
	const PlayerRagdoll *doll = ragdoll();
	return doll != nullptr && doll->is_active() ? bone_body(doll->get_bodies(), p_name) : nullptr;
}

LabValue<bool> RagdollCheck::until(std::function<bool()> p_done, int p_limit, String p_what) {
	for (int i = 0; i < p_limit; i++) {
		if (p_done()) {
			co_return true;
		}
		co_await lab_physics_frame(this);
	}
	check(false, "never happened: " + p_what);
	co_return false;
}

// --- how a body lies ---

LabTask RagdollLimpCheck::play() {
	const struct {
		const char *name;
		Vector3 impulse;
	} cases[] = { { "stun-back", Vector3(0.0, 80.0, 420.0) }, { "stun-front", Vector3(0.0, 40.0, -420.0) }, { "stun-side", Vector3(420.0, 40.0, 0.0) }, { "die", Vector3() } };
	lab_box(this, Vector3(40.0, 0.4, 40.0), Vector3(0.0, -0.2, 0.0));
	lab_box_mesh(this, Vector3(40.0, 0.4, 40.0), Vector3(0.0, -0.2, 0.0), lab_paint(Color(0.8, 0.8, 0.78)));
	lab_sun(this, Vector3());
	for (const auto &one : cases) {
		const bool dead = one.impulse == Vector3();
		if (player != nullptr) {
			player->queue_free();
			co_await lab_process_frame(this);
		}
		player = lab_scene<Player>("res://actors/player/player.tscn");
		player->third_person_start = false;
		add_child(player);
		player->set_global_position(Vector3(0.0, 0.05, 0.0));
		co_await lab_physics_frames(this, 41);
		skeleton = player->skeleton;
		watching = up = false;
		if (dead) {
			Object::cast_to<Health>(player->health)->apply_damage(1000.0);
		} else {
			player->connect("got_up", callable_mp(this, &RagdollLimpCheck::on_got_up));
			skeleton->connect("skeleton_updated", callable_mp(this, &RagdollLimpCheck::on_pose));
			player->stun(one.impulse, 6.0); // (it stands up after 1 s of lying: judge it just before)
		}
		const auto lying = [this]() { return body("pelvis") != nullptr ? ragdoll()->lying_seconds() : 0.0; };
		if (!co_await until([&]() { return lying() > (dead ? 0.0 : 0.85); }, 1200, vformat("%s: the body lying on the floor", one.name))) {
			break;
		}
		if (dead) {
			co_await lab_physics_frames(this, 100);
		}
		judge(one.name, dead);
		if (!dead) { // (the stunned body gets up next: watch every bone of the final pose until it is up)
			lowest = 99.0;
			low_frames = 0;
			last_low_frame = -1;
			watching = true;
			if (!co_await until([this]() { return up; }, 1200, vformat("%s: the get-up", one.name))) {
				break;
			}
			watching = false;
			UtilityFunctions::print(vformat("LIMP %s get-up: lowest bone %.3f m (%s), %d frames below", one.name, lowest, lowest_bone, low_frames));
			check(lowest >= -0.05, vformat("%s: a bone %.3f m under the floor in the get-up (limit 0.05)", one.name, -lowest));
		}
	}
	finish();
}

void RagdollLimpCheck::on_got_up() {
	up = true;
}

void RagdollLimpCheck::on_pose() {
	if (!watching) {
		return;
	}
	for (int bone = 1; bone < skeleton->get_bone_count(); bone++) { // (bone 0 is the helper root, which lies under the body)
		const double y = skeleton->get_global_transform().xform(skeleton->get_bone_global_pose(bone).origin).y;
		const int64_t frame = Engine::get_singleton()->get_physics_frames();
		if (y < -0.05 && frame != last_low_frame) {
			last_low_frame = frame;
			low_frames++;
		}
		if (y < lowest) {
			lowest = y;
			lowest_bone = skeleton->get_bone_name(bone);
		}
	}
}

void RagdollLimpCheck::judge(const String &p_name, bool p_dead) {
	const double knee_limit = p_dead ? 0.30 : 0.65; // m, the calf joint. (A body that fell on its back is judged while its knees are still coming down)
	constexpr double HAND_LIMIT = 0.22; // m from the chest
	const Vector3 chest = body("spine_03")->get_global_position(), pelvis = body("pelvis")->get_global_position();
	const double knee = MAX(body("calf_l")->get_global_position().y, body("calf_r")->get_global_position().y), speed = body("pelvis")->get_linear_velocity().length();
	double hand = INFINITY;
	for (const char *arm : { "lowerarm_l", "lowerarm_r" }) {
		const Vector3 wrist = body(arm)->get_global_position();
		hand = MIN(hand, (double)Geometry3D::get_singleton()->get_closest_point_to_segment(wrist, pelvis, chest).distance_to(wrist));
	}
	const String numbers = vformat("%s: knee %.2f (max %.2f) hand-from-chest %.2f (min %.2f) speed %.2f", p_name, knee, knee_limit, hand, HAND_LIMIT, speed);
	UtilityFunctions::print("LIMP ", numbers);
	check(knee <= knee_limit && hand >= HAND_LIMIT && (!p_dead || speed <= 0.3), numbers);
}

// --- the lab ---

namespace {
constexpr int SETTLE_FRAMES = 40, SIM_FRAMES = 540;
constexpr double LIMIT_TOLERANCE = 30.0; // deg: the solver's limits are soft; for a few frames after an impact a joint leans past its range
constexpr double MAX_SPEED = 14.0; // m/s of any body: faster is an explosion
constexpr double FLOOR_TOLERANCE = 0.05, REST_SPEED = 0.25; // m; m/s of the fastest body at the end
constexpr double REST_PELVIS_HEIGHT = 0.38; // m: the pelvis of a body on the floor (one kneeling folded over its arms is 0.32-0.34)
constexpr double FETAL_KNEE_MIN = 45.0, FETAL_HIP_MIN = 25.0; // deg of mean flexion at the end

struct Blow {
	const char *scenario;
	Vector3 impulse;
};
const Blow BLOWS[] = { // on the lab's bare ragdoll. The character faces -z: "pushback" is from the front
	{ "push", Vector3(0.0, 0.0, -260.0) }, { "pushback", Vector3(0.0, 0.0, 260.0) }, { "pushside", Vector3(260.0, 0.0, 0.0) }
};
const Blow REAL_BLOWS[] = { // through Player.stun, or Player.hit for the staggers
	{ "push", Vector3(0.0, 40.0, -260.0) }, { "pushback", Vector3(0.0, 40.0, 260.0) }, { "pushside", Vector3(260.0, 40.0, 0.0) },
	{ "fast", Vector3(0.0, 60.0, -900.0) }, // a car's
	{ "stagger1", Vector3(0.0, 0.0, -100.0) }, { "stagger2", Vector3(0.0, 0.0, -190.0) }, { "stagger_side", Vector3(200.0, 0.0, 0.0) },
	{ "stagger3", Vector3(0.0, 0.0, -280.0) }, // ends in a fall
	{ "getup", Vector3(0.0, 30.0, -260.0) }, // a short stun: the get-up is what is looked at
	{ "ledge", Vector3(0.0, 0.0, -110.0) }, { "wall", Vector3(0.0, 30.0, -330.0) }
};

template <size_t N>
Vector3 blow_of(const Blow (&p_blows)[N], const String &p_scenario) {
	for (const Blow &blow : p_blows) {
		if (p_scenario == blow.scenario) {
			return blow.impulse;
		}
	}
	return Vector3();
}

double bend(const Vector3 &p_a, const Vector3 &p_b, const Vector3 &p_c) {
	return Math::rad_to_deg((p_b - p_a).angle_to(p_c - p_b));
}
} // namespace

void RagdollLab::build() {
	lab_floor(this, 40.0);
	if (scenario == "wall" || lab_flag("--wall")) { // in front of the character, 1.6 m away
		lab_box(this, Vector3(6.0, 3.0, 0.4), Vector3(0.0, 1.5, -1.9));
		lab_box_mesh(this, Vector3(6.0, 3.0, 0.4), Vector3(0.0, 1.5, -1.9));
	}
	if (scenario == "ledge") { // a 1.8 m platform; the character stands at its edge and is shoved off it
		lab_box(this, Vector3(5.0, 1.8, 4.0), Vector3(0.0, 0.9, 2.1));
		lab_box_mesh(this, Vector3(5.0, 1.8, 4.0), Vector3(0.0, 0.9, 2.1), lab_paint(Color(0.35, 0.45, 0.7)));
	}
	lab_box_mesh(this, Vector3(40.0, 0.02, 40.0), Vector3(0.0, -0.01, 0.0));
	lab_sun(this, Vector3(-50.0, 30.0, 0.0));
	lab_sky(this, Color(0.08, 0.09, 0.11), Color(0.6, 0.62, 0.68));
	camera = memnew(Camera3D);
	add_child(camera);
	camera->look_at_from_position(Vector3(2.8, 1.5, 2.8), Vector3(0.0, 0.5, 0.0));
	camera->set_current(true);
	player = lab_player(this, scenario == "ledge" ? Vector3(0.0, 1.85, 0.3) : Vector3(0.0, 0.05, 0.0));
}

LabTask RagdollLab::play() {
	scenario = lab_argument("--scenario", "fall");
	real = scenario == "die" || !lab_env("RAG_REAL").is_empty() || lab_flag("--real");
	const bool pictures = !lab_env("RAG_SHOT").is_empty();
	build();
	co_await lab_physics_frames(this, SETTLE_FRAMES);
	skeleton = player->skeleton;
	if (!strike()) {
		co_return;
	}
	for (since = 0; since < SIM_FRAMES; since++) {
		if (since > 0) {
			co_await lab_physics_frame(this);
		}
		if (doll.is_null()) {
			doll = Ref<PlayerRagdoll>(ragdoll()); // (a stagger that ended in a fall)
		}
		if (doll.is_valid()) {
			debug();
			if (!real) {
				doll->step(get_physics_process_delta_time());
			}
			if (since > 0 && doll->is_active()) {
				measure();
			}
			if (real && scenario != "die" && end.seen && !doll->is_active()) {
				break; // (it has lain long enough and got up: the verdict is on the body as it lay)
			}
		}
		if (pictures || lab_flag("--real")) {
			look();
		}
	}
	grade();
}

// The blow. `--real` (the recordings use it) goes through the game's own path: the cloth taps, the capsule following the pelvis, the get-up. The lab's bare
// ragdoll does none of that, so the saved character's clothes stay in the standing pose while the body flies.
bool RagdollLab::strike() {
	if (scenario == "die") { // the player's health runs out: Player hands the body to the ragdoll and steps it itself
		player->ragdoll_death_seconds = 120.0;
		Object::cast_to<Health>(player->health)->apply_damage(1.0e9);
		doll = Ref<PlayerRagdoll>(ragdoll());
		check(doll.is_valid(), "the player did not start a ragdoll when it died");
		if (doll.is_null()) {
			finish();
			return false;
		}
		UtilityFunctions::print(vformat("RAGDOLL_STARTED bodies=%d scenario=die", doll->get_bodies().size()));
		return true;
	}
	if (real) {
		const Vector3 impulse = blow_of(REAL_BLOWS, scenario) * lab_env("RAG_IMPULSE", "1").to_float();
		if (scenario == "jump") {
			player->set_velocity(Vector3(0.0, 3.0, 0.0));
		}
		if (scenario.begins_with("stagger")) {
			player->hit(impulse, 20.0);
		} else {
			player->stun(impulse, scenario == "getup" ? 2.0 : 20.0);
		}
		UtilityFunctions::print(String("RAGDOLL_STARTED real scenario=") + scenario);
		return true;
	}
	player->set_physics_process(false);
	doll.instantiate();
	if (!doll->build(skeleton, Array::make(player))) {
		check(false, "build");
		finish();
		return false;
	}
	const TypedArray<Node> mixers = player->find_children("*", "AnimationMixer", true, false);
	for (int64_t i = 0; i < mixers.size(); i++) {
		Object::cast_to<AnimationMixer>(mixers[i])->set_active(false);
	}
	doll->set_curl_strength(lab_env("RAG_CURL", String::num(doll->get_curl_strength())).to_float());
	doll->set_curl_pose_strength(lab_env("RAG_POSE", String::num(doll->get_curl_pose_strength())).to_float()); // (how far the body is posed towards the curl when the simulation starts)
	doll->start(scenario == "jump" ? Vector3(0.0, 3.0, 0.0) : Vector3(), blow_of(BLOWS, scenario));
	UtilityFunctions::print(vformat("RAGDOLL_STARTED bodies=%d scenario=%s", doll->get_bodies().size(), scenario));
	return true;
}

void RagdollLab::measure() {
	const Dictionary bodies = doll->get_bodies(), rig = doll->get_rig(), angles = doll->joint_angles();
	double fastest = 0.0;
	const Array names = bodies.keys(), joints = rig.keys();
	for (int64_t i = 0; i < names.size(); i++) {
		const PhysicalBone3D *one = Object::cast_to<PhysicalBone3D>(bodies[names[i]]);
		const Vector3 at = one->get_global_position();
		if (Math::is_nan(at.x) || Math::is_nan(at.y) || Math::is_nan(at.z)) {
			nan = true;
			return;
		}
		const double speed = one->get_linear_velocity().length();
		fastest = MAX(fastest, speed);
		lowest = MIN(lowest, (double)at.y);
		if (String(names[i]) == "Head") {
			head_lowest = MIN(head_lowest, (double)at.y);
			head_impact = at.y < 0.35 ? MAX(head_impact, speed) : head_impact;
		}
	}
	worst_speed = MAX(worst_speed, fastest);
	for (int64_t i = 0; i < joints.size(); i++) {
		const Dictionary entry = rig[joints[i]], spec = entry["spec"];
		const Vector3 angle = angles.get(joints[i], Vector3());
		for (int axis = 0; axis < 3; axis++) {
			const Array limits = spec[axis == 0 ? "x" : (axis == 1 ? "y" : "z")];
			const double low = limits[0], high = limits[1];
			const double value = axis == 1 ? Math::wrapf(angle.y - (double)entry["twist_neutral"], -180.0, 180.0) : (double)angle[axis];
			const double excess = MAX(low - value, value - high);
			if (excess > worst_excess) {
				worst_excess = excess;
				worst_joint = vformat("f%d %s.%s=%.0f [%.0f,%.0f]", since, joints[i], axis == 0 ? "flex" : (axis == 1 ? "twist" : "swing"), value, low, high);
			}
		}
	}
	const auto flex = [&](const char *p_left, const char *p_right) { return (Vector3(angles.get(p_left, Vector3())).x + Vector3(angles.get(p_right, Vector3())).x) * 0.5; };
	end = { true, fastest, flex("calf_l", "calf_r"), flex("thigh_l", "thigh_r"), bone_body(bodies, "pelvis")->get_global_position().y };
}

// The lab's camera follows the body (a hard blow throws it far); pictures of the fall, windowed.
void RagdollLab::look() {
	camera->make_current(); // (the player's own camera takes over otherwise)
	const PhysicalBone3D *pelvis = doll.is_valid() ? bone_body(doll->get_bodies(), "pelvis") : nullptr;
	const Vector3 at = pelvis != nullptr ? pelvis->get_global_position() : player->get_global_position() + UP * 0.7;
	if (since > 0) {
		camera->look_at_from_position(at + Vector3(2.4, 1.2, scenario == "wall" ? 2.2 : (scenario == "ledge" ? 2.4 : -2.2)), at + UP * 0.2);
	}
	const String folder = lab_env("RAG_SHOT");
	if (!folder.is_empty() && lab_env("RAG_SHOT_FRAMES", "6,14,22,30,40,52,66,90,130,200").split(",").has(String::num_int64(since))) {
		lab_picture(this, vformat("%s/rag_%s_%03d.png", folder, scenario, since));
	}
}

void RagdollLab::debug() {
	static const bool wanted = !lab_env("DBG_RAG").is_empty(), ik = !lab_env("DBG_IK").is_empty();
	if (ik && doll->is_active() && since % 15 == 0) {
		UtilityFunctions::print(vformat("IK_CHECK f=%d %s", since, doll->ik_check()));
	}
	if (wanted && (since == 2 || since == 20)) {
		UtilityFunctions::print("RAGDOLL_EARLY f=", since);
		dump();
	}
}

// Every joint's measured angles, and the plain bend of a knee and an elbow: what is drawn, and the physics bodies'.
void RagdollLab::dump() const {
	const Dictionary angles = doll->joint_angles(), bodies = doll->get_bodies();
	const Array names = doll->get_rig().keys();
	for (int64_t i = 0; i < names.size(); i++) {
		const Vector3 angle = angles.get(names[i], Vector3());
		UtilityFunctions::print(vformat("RAGDOLL_JOINT %-11s flex=%6.1f twist=%6.1f swing=%6.1f", names[i], angle.x, angle.y, angle.z));
	}
	const char *chains[][2][3] = { { { "thigh_l", "calf_l", "foot_l" }, { "LeftUpLeg", "LeftLeg", "LeftFoot" } }, { { "upperarm_l", "lowerarm_l", "hand_l" }, { "LeftArm", "LeftForeArm", "LeftHand" } } };
	for (const auto &chain : chains) {
		Vector3 drawn[3], simulated[3];
		bool whole = true;
		for (int i = 0; i < 3; i++) {
			drawn[i] = doll->pose_of(skeleton->find_bone(player->body->resolve_bone_name(chain[1][i]))).origin;
			const PhysicalBone3D *one = bone_body(bodies, chain[0][i]);
			simulated[i] = one != nullptr ? one->get_global_position() : Vector3();
			whole = whole && one != nullptr;
		}
		UtilityFunctions::print(vformat("RAGDOLL_GEOM %s bend: drawn %.0f deg, bodies %s", chain[0][1], bend(drawn[0], drawn[1], drawn[2]), whole ? vformat("%.0f deg", bend(simulated[0], simulated[1], simulated[2])) : String("-")));
	}
}

void RagdollLab::grade() {
	if (doll.is_null()) { // (a small blow that only staggers has to have stayed on its feet. Any other scenario without a ragdoll has tested nothing)
		check(scenario.begins_with("stagger") && !player->is_stunned(), "no ragdoll was started");
		UtilityFunctions::print("RAGDOLL_DETAIL stagger only");
		finish();
		return;
	}
	check(end.seen, "the ragdoll never simulated");
	const bool hard = scenario == "fast" || scenario == "wall" || scenario == "ledge"; // (meant to be fast and to whip the joints)
	check(!nan, "NaN");
	check(worst_speed <= (hard ? 25.0 : MAX_SPEED), vformat("explosion %.1f m/s", worst_speed));
	check(worst_excess <= (hard ? 70.0 : LIMIT_TOLERANCE), vformat("joint past its limit by %.0f deg (%s)", worst_excess, worst_joint));
	check(lowest >= -(hard ? 0.08 : FLOOR_TOLERANCE), vformat("a bone %.3f m under the floor", lowest));
	check(end.fastest <= REST_SPEED, vformat("still moving %.2f m/s", end.fastest));
	check(end.pelvis <= REST_PELVIS_HEIGHT, vformat("pelvis %.2f m up (not lying)", end.pelvis));
	check(lab_flag("--no-fetal") || (end.knee >= FETAL_KNEE_MIN && end.hip >= FETAL_HIP_MIN), vformat("not curled: knee %.0f hip %.0f deg", end.knee, end.hip));
	if (!lab_env("DBG_RAG").is_empty()) {
		dump();
	}
	UtilityFunctions::print(vformat("RAGDOLL_HEAD head_impact_speed=%.2f head_lowest=%.2f reflex=%s", head_impact, head_lowest, lab_env("RAG_NO_REFLEX").is_empty()));
	UtilityFunctions::print("RAGDOLL_GRABS ", doll->get_grabs(), " floor_catch_frames ", doll->get_floor_catches());
	UtilityFunctions::print(vformat("RAGDOLL_DETAIL worst_speed=%.1f worst_excess=%.0f (%s) lowest=%.3f rest_speed=%.2f pelvis=%.2f knee=%.0f hip=%.0f", worst_speed, worst_excess, worst_joint, lowest, end.fastest, end.pelvis, end.knee, end.hip));
	finish();
}

// --- a second blow ---

LabTask RagdollRehitCheck::play() {
	lab_floor(this, 60.0);
	player = lab_player(this);
	co_await lab_physics_frames(this, 40);
	skeleton = player->skeleton;
	skeleton->connect("skeleton_updated", callable_mp(this, &RagdollRehitCheck::on_pose));
	player->stun(Vector3(0.0, 40.0, -260.0), 8.0);
	if (co_await until([this]() { return body("pelvis") != nullptr && ragdoll()->lying_seconds() > 0.2; }, 400, "the first fall")) {
		co_await hit_while_down();
		if (co_await until([this]() { return on_feet(); }, 600, "the first get-up")) {
			co_await hit_while_getting_up();
		}
	}
	co_await under_the_sweeper();
	finish();
}

void RagdollRehitCheck::on_pose() {
	shown = skeleton->get_global_transform().xform(skeleton->get_bone_global_pose(skeleton->find_bone(player->body->resolve_bone_name("Hips"))).origin).y;
}

LabTask RagdollRehitCheck::hit_while_down() {
	const double before = body("pelvis")->get_global_position().x; // (the second blow is sideways to the first, so the first fall cannot count)
	const bool reacted = player->stun(Vector3(300.0, 80.0, 0.0), 8.0);
	co_await lab_physics_frames(this, 30);
	const double moved = body("pelvis") != nullptr ? body("pelvis")->get_global_position().x - before : 0.0;
	UtilityFunctions::print(vformat("REHIT_DOWN reacted=%s moved=%.2f m", reacted, moved));
	check(reacted && moved >= 0.3, vformat("a blow on the lying body did nothing (reacted %s, moved %.2f m)", reacted, moved));
}

LabTask RagdollRehitCheck::hit_while_getting_up() {
	co_await lab_physics_frames(this, 25);
	const double before = shown;
	const bool reacted = player->hit(Vector3(0.0, 40.0, -300.0), 8.0);
	if (!reacted || !player->is_stunned()) {
		check(false, vformat("a hard blow during the get-up did not knock the character down (reacted %s, stunned %s)", reacted, player->is_stunned()));
		co_return;
	}
	if (!co_await until([this]() { return body("pelvis") != nullptr; }, 60, "the second fall")) {
		co_return;
	}
	const double first = body("pelvis")->get_global_position().y; // the first simulated frame
	UtilityFunctions::print(vformat("REHIT_UP reacted=%s pelvis_shown=%.2f first_simulated=%.2f", reacted, before, first));
	check(Math::abs(first - before) <= 0.1, vformat("the second fall jumped from %.2f m to %.2f m", before, first));
	if (co_await until([this]() { return on_feet(); }, 600, "the second get-up")) {
		co_await lab_physics_frames(this, 300);
		check(player->body->anim_player->is_active() && shown >= 0.7, vformat("not standing after the second get-up (pelvis %.2f m)", shown));
	}
}

void RagdollRehitCheck::on_stunned(const Vector3 &) {
	hits++;
	hits_down += stood ? 0 : 1;
	stood = false;
}

void RagdollRehitCheck::on_got_up() {
	stood = true;
}

LabTask RagdollRehitCheck::under_the_sweeper() {
	co_await until([this]() { return on_feet(); }, 600, "a free character before the course");
	co_await lab_physics_frames(this, 300);
	LabStunCourse *course = memnew(LabStunCourse);
	course->set_position(Vector3(20.0, 0.0, 0.0));
	add_child(course);
	player->connect("stunned", callable_mp(this, &RagdollRehitCheck::on_stunned));
	player->connect("got_up", callable_mp(this, &RagdollRehitCheck::on_got_up));
	player->set_global_position(course->get_position() + Vector3(0.0, 0.3, -14.3)); // (close to the bar's axis: a light blow that leaves it within reach)
	player->set_velocity(Vector3());
	course->set_player(player);
	co_await lab_physics_frames(this, 1200);
	UtilityFunctions::print(vformat("REHIT_COURSE hits=%d before_standing=%d", hits, hits_down));
	check(hits_down > 0, vformat("the sweeper never hit the character again before it stood up (%d hits)", hits));
}

// --- staggers ---

LabTask RagdollStaggerCheck::play() {
	enum Expected { STAGGER, TRY_THEN_FALL, FALL };
	const struct {
		const char *name;
		double speed;
		Expected expected;
	} cases[] = { { "small", 1.2, STAGGER }, { "medium", 3.2, TRY_THEN_FALL }, { "hard", 6.0, FALL } };
	lab_floor(this, 60.0);
	lab_sun(this, Vector3());
	player = lab_player(this, Vector3(0.0, 0.1, 0.0));
	player->connect("stunned", callable_mp(this, &RagdollStaggerCheck::on_stunned));
	player->connect("staggered", callable_mp(this, &RagdollStaggerCheck::on_staggered));
	for (const auto &one : cases) {
		co_await lab_physics_frames(this, 40);
		const Vector3 start = player->get_global_position();
		stunned_at = staggered_at = -1;
		frame = 0;
		player->hit(Vector3(0.0, 0.0, -one.speed * Player::body_mass()), 3.0);
		double tilt = 0.0;
		while (frame < 300) {
			co_await lab_physics_frame(this);
			frame++;
			tilt = MAX(tilt, (double)player->skeleton->get_global_basis().get_column(1).angle_to(UP));
		}
		const Vector3 at = player->get_global_position();
		const double moved = Vector2(at.x - start.x, at.z - start.z).length();
		UtilityFunctions::print(vformat("STAGGER %s %.1f m/s: staggered=%s stunned=%s moved=%.2f m tilt=%.0f deg up=%s", one.name, one.speed, staggered_at >= 0, stunned_at >= 0, moved, Math::rad_to_deg(tilt),
				!player->is_stunned() && !player->is_staggering()));
		if (one.expected == STAGGER) {
			check(stunned_at < 0, "the small blow made a ragdoll");
			check(staggered_at >= 0 && moved >= 0.15 && moved <= 2.0, vformat("the small blow did not stagger the body a little (moved %.2f m)", moved));
		} else if (one.expected == TRY_THEN_FALL) {
			check(staggered_at >= 0 && stunned_at - staggered_at >= 10, "the medium blow did not stagger and then fall");
		} else {
			check(stunned_at >= 0 && staggered_at < 0, "the hard blow did not fall at once");
		}
		player->set_global_position(Vector3(0.0, 0.1, 0.0)); // the next case starts standing
		player->set_velocity(Vector3());
		if (player->is_stunned()) {
			player->_stun_left = 0.01; // (the recovery runs next tick)
		}
	}
	finish();
}

// --- probes ---

LabTask RagdollProbe::play() {
	PhysicalBone3D *bone = memnew(PhysicalBone3D);
	bone->set_joint_type(PhysicalBone3D::JOINT_TYPE_6DOF);
	PackedStringArray names, bones;
	const TypedArray<Dictionary> properties = bone->get_property_list();
	for (int64_t i = 0; i < properties.size(); i++) {
		const String name = Dictionary(properties[i])["name"];
		if (name.begins_with("joint_constraints/x") || name.begins_with("joint_") || name.contains("damp") || name == "body_offset") {
			names.push_back(name);
		}
	}
	memdelete(bone);
	UtilityFunctions::print("PROBE_PROPS ", String(", ").join(names));
	player = lab_player(this);
	co_await lab_process_frames(this, 2);
	skeleton = player->skeleton;
	for (int i = 0; i < skeleton->get_bone_count(); i++) {
		bones.push_back(vformat("%d:%s<%d", i, skeleton->get_bone_name(i), skeleton->get_bone_parent(i)));
	}
	UtilityFunctions::print("PROBE_BONES ", String(" ").join(bones));
	for (const char *role : { "Hips", "Spine", "Spine2", "Head", "LeftUpLeg", "LeftLeg", "LeftFoot", "LeftToeBase", "LeftArm", "LeftForeArm", "LeftHand", "RightUpLeg" }) {
		const int at = skeleton->find_bone(player->body->resolve_bone_name(role));
		if (at >= 0) {
			UtilityFunctions::print("PROBE_REST ", role, " ", skeleton->get_bone_global_rest(at).origin);
		}
	}
	UtilityFunctions::print("PROBE_SKEL ", skeleton->get_path(), " modifiers: ", skeleton->get_children());
	get_tree()->quit();
}

LabTask RagdollJointProbe::play() {
	const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
	const String mode = args.is_empty() ? String("hinge90") : args[args.size() - 1];
	lab_box(this, Vector3(40.0, 1.0, 20.0), Vector3(0.0, -0.5, 0.0));
	Skeleton3D *chain = memnew(Skeleton3D);
	chain->add_bone("a");
	chain->add_bone("b");
	chain->set_bone_parent(1, 0);
	chain->set_bone_rest(0, Transform3D(Basis(), Vector3(0.0, 1.0, 0.0)));
	chain->set_bone_rest(1, Transform3D(Basis(), Vector3(0.0, 0.5, 0.0)));
	chain->reset_bone_poses();
	chain->set_rotation_degrees(Vector3(0.0, 0.0, 20.0)); // tilted, or the capsules stay balanced on their ends
	add_child(chain);
	PhysicalBoneSimulator3D *simulator = memnew(PhysicalBoneSimulator3D);
	chain->add_child(simulator);
	PhysicalBone3D *bodies[2];
	for (int i = 0; i < 2; i++) {
		bodies[i] = memnew(PhysicalBone3D);
		bodies[i]->set("bone_name", i == 0 ? "a" : "b");
		simulator->add_child(bodies[i]);
		Ref<CapsuleShape3D> capsule;
		capsule.instantiate();
		capsule->set_radius(0.08);
		capsule->set_height(0.5);
		CollisionShape3D *shape = memnew(CollisionShape3D);
		shape->set_shape(capsule);
		shape->set_position(Vector3(0.0, 0.25, 0.0));
		bodies[i]->add_child(shape);
	}
	PhysicalBone3D *joint = bodies[1];
	const auto limit = [&](const String &p_axis, double p_low, double p_high) {
		joint->set("joint_constraints/" + p_axis + "angular_limit_enabled", true);
		joint->set("joint_constraints/" + p_axis + "angular_limit_lower", Math::deg_to_rad(p_low));
		joint->set("joint_constraints/" + p_axis + "angular_limit_upper", Math::deg_to_rad(p_high));
	};
	if (mode.begins_with("hinge")) {
		joint->set_joint_type(PhysicalBone3D::JOINT_TYPE_HINGE);
		if (mode == "hinge90") {
			limit("", 0.0, 90.0);
		}
	} else if (mode == "cone") {
		joint->set_joint_type(PhysicalBone3D::JOINT_TYPE_CONE);
		joint->set("joint_constraints/swing_span", Math::deg_to_rad(30.0));
		joint->set("joint_constraints/twist_span", Math::deg_to_rad(10.0));
	} else if (mode == "sixdof" || mode.begins_with("open_")) {
		joint->set_joint_type(PhysicalBone3D::JOINT_TYPE_6DOF);
		for (const char *axis : { "x", "y", "z" }) {
			const double span = mode == "sixdof" ? 20.0 : (mode.trim_prefix("open_") == axis ? 170.0 : 1.0);
			limit(String(axis) + "/", -span, span);
		}
	} else {
		joint->set_joint_type(PhysicalBone3D::JOINT_TYPE_PIN);
	}
	simulator->physical_bones_start_simulation();
	bodies[1]->apply_central_impulse(Vector3(0.0, 0.0, 4.0)); // (across the fall, or the chain lies down straight whatever the joint allows)
	co_await lab_physics_frames(this, 300);
	const Vector3 axis_a = bodies[0]->get_global_basis().get_column(1), axis_b = bodies[1]->get_global_basis().get_column(1), step(0.01, 0.01, 0.01);
	UtilityFunctions::print(vformat("PROBE3 mode=%s angle between capsules=%.0f deg a=%s b=%s axis_a=%s axis_b=%s", mode, Math::rad_to_deg(axis_a.angle_to(axis_b)), bodies[0]->get_global_position().snapped(step),
			bodies[1]->get_global_position().snapped(step), axis_a.snapped(step), axis_b.snapped(step)));
	get_tree()->quit();
}

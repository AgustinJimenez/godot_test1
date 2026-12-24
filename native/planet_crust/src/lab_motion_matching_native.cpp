#include "lab_motion_matching_native.h"

#include "human_avatar_native.h"
#include "lab_stage_native.h"

#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/time.hpp>

#include <map>

using namespace godot;

void MatchStage::build(Node *p_lab, int p_font_size) {
	Dictionary look_of;
	look_of["gender"] = "male";
	look_of["clothes"] = "villager";
	Node *character = HumanAvatar::build(look_of, 1, false);
	body = memnew(Node3D);
	p_lab->add_child(body);
	body->add_child(character);
	skeleton = Object::cast_to<Skeleton3D>(character->find_child("Skeleton3D", true, false));
	roles = lab_roles(skeleton);
	lab_sun(p_lab, Vector3(-50.0, 30.0, 0.0))->set_shadow(true);
	lab_sky(p_lab, Color(0.32, 0.34, 0.37), Color(0.6, 0.6, 0.65));
	camera = memnew(Camera3D);
	camera->set_fov(50.0);
	p_lab->add_child(camera);
	camera->make_current();
	CanvasLayer *layer = memnew(CanvasLayer);
	label = memnew(Label);
	label->set_position(Vector2(16.0, 12.0));
	label->add_theme_font_size_override("font_size", p_font_size);
	label->add_theme_color_override("font_outline_color", Color(0, 0, 0));
	label->add_theme_constant_override("outline_size", 6);
	layer->add_child(label);
	p_lab->add_child(layer);
}

void MatchStage::look() {
	const double angle = Math::deg_to_rad(yaw);
	const Vector3 target = body->get_position() + Vector3(0, 1.0, 0);
	camera->look_at_from_position(target + Vector3(Math::sin(angle), 0.25, Math::cos(angle)) * distance, target);
}

// ---- played with the keys

constexpr double WALL_TOP = 2.6; // m

namespace {
struct Cue { // what the demo holds from its time on
	double at;
	Vector2 move;
	const char *gait = "jog";
	const char *action = ""; // given once, as the cue starts
	double face = NAN;
	bool crouch = false;
	double shimmy = 0.0;
	bool to_ledge = false; // starts by putting the body at the place of the ledge
};
const std::vector<Cue> &demo_cues() {
	static const std::vector<Cue> cues = {
		{ 0.0, Vector2() },
		{ 1.5, Vector2(0, 1), "walk" },
		{ 4.0, Vector2(0, 1), "jog" },
		{ 6.5, Vector2(0, 1), "run" },
		{ 9.0, Vector2(0, 1), "sprint" },
		{ 11.0, Vector2(0, 1), "run" },
		{ 12.0, Vector2(1, 1), "jog" },
		{ 14.0, Vector2(1, -0.2), "jog" },
		{ 16.0, Vector2(-1, -1), "run" },
		{ 18.0, Vector2() },
		{ 19.5, Vector2(1, 0), "walk", "", 0.0 },
		{ 21.5, Vector2(-1, 0), "walk", "", 0.0 },
		{ 23.5, Vector2(0, -1), "walk", "", 0.0 },
		{ 25.0, Vector2(), "jog", "", NAN, true },
		{ 26.5, Vector2(0, 1), "jog", "", NAN, true },
		{ 29.0, Vector2(), "jog", "", NAN, true },
		{ 30.0, Vector2() },
		{ 31.0, Vector2(), "jog", "jump" },
		{ 34.0, Vector2(0, 1), "run" },
		{ 36.0, Vector2(0, 1), "run", "runjump" },
		{ 39.0, Vector2(0, 1), "run" },
		{ 40.5, Vector2(0, 1), "run", "vault" },
		{ 43.5, Vector2(0, 1), "run" },
		{ 45.0, Vector2(0, 1), "run", "roll" },
		{ 48.0, Vector2(0, 1), "run" },
		{ 49.5, Vector2(0, 1), "sprint", "slide" },
		{ 52.5, Vector2() },
		{ 54.0, Vector2(), "jog", "", NAN, false, 0.0, true },
		{ 55.0, Vector2(), "jog", "grab" },
		{ 58.5, Vector2() },
		{ 60.0, Vector2(), "jog", "", NAN, false, -1.0 },
		{ 63.0, Vector2(), "jog", "", NAN, false, 1.0 },
		{ 66.0, Vector2() },
		{ 67.5, Vector2(), "jog", "pullup" },
		{ 72.0, Vector2() },
	};
	return cues;
}

Vector3 ahead(double p_yaw) {
	return Vector3(Math::sin(p_yaw), 0, Math::cos(p_yaw));
}
} // namespace

void MotionMatchPlay::_ready() {
	const LabOptions options;
	demo = options.text("demo") == "1";
	view_yaw = options.number("yaw", 25.0);
	stage.build(this, 24);
	stage.yaw = view_yaw;
	stage.distance = options.number("dist", 6.0);
	lab_box_mesh(this, Vector3(200.0, 0.1, 200.0), Vector3(0, -0.05, 0), lab_paint(Color(0.62, 0.62, 0.64)));
	const Ref<StandardMaterial3D> blue = lab_paint(Color(0.25, 0.3, 0.8));
	for (int x = -6; x <= 6; x++) { // a post every 5 m
		for (int z = -6; z <= 13; z++) {
			lab_box_mesh(this, Vector3(0.06, 0.3, 0.06), Vector3(x * 5.0, 0.15, z * 5.0), blue);
		}
	}
	match.instantiate();
	if (!match->setup(stage.skeleton, stage.roles)) {
		match.unref();
		get_tree()->quit(1);
		return;
	}
	match->place(Vector2(), 0.0);
}

void MotionMatchPlay::_physics_process(double p_delta) {
	if (match.is_null()) {
		return;
	}
	clock += p_delta;
	const Dictionary input = demo ? demo_input() : keys();
	if (String(input.get("action", "")) == "vault" && match->get_state() == "ground") { // (a low wall appears where the vault will be)
		const Vector3 at = stage.body->get_position() + ahead(match->get_yaw()) * 1.8 + Vector3(0, 0.45, 0);
		lab_box_mesh(this, Vector3(4.0, 0.9, 0.4), at, lab_paint(Color(0.55, 0.45, 0.35)))->set_rotation(Vector3(0, match->get_yaw(), 0));
	}
	match->update(p_delta, input);
	const String action = match->get_action_name();
	const bool hanging = match->get_state() == "hang";
	if (action == "grab" && !ledge) {
		place_ledge();
	}
	double target = ground, rate = 6.0; // where the body's height goes, and at how many m/s
	if (hanging || action == "grab") {
		hang_time += hanging ? p_delta : 0.0;
		if (hanging && hang_time > 1.0 && !hang_measured && match->get_clip_name().begins_with("Hang")) {
			const auto hand = [this](const char *p_role) { return stage.skeleton->get_bone_global_pose(stage.skeleton->find_bone(stage.roles[p_role])).origin.y; };
			const double hands = (hand("LeftHand") + hand("RightHand")) * 0.5;
			hang_height = WALL_TOP - hands + 0.04;
			hang_measured = true;
			UtilityFunctions::print(vformat("MMPLAY hands %.2f m above the feet while hanging -> body lifted to %.2f", hands, hang_height));
			target = hang_height;
		}
		target = hang_height;
		rate = 2.5;
	} else if (action == "pullup") {
		ground = target = WALL_TOP;
		rate = 1.1;
	} else if (action == "letgo") {
		ground = target = 0.0;
		rate = 3.0;
	}
	height = Math::move_toward(height, target, rate * p_delta);
	stage.body->set_position(Vector3(match->get_position().x, height, match->get_position().y));
	stage.body->set_rotation(Vector3(0, match->get_yaw(), 0));
	const bool at_ledge = hanging || action == "grab" || action == "pullup" || action == "letgo" || ground > 0.1;
	stage.yaw = Math::rad_to_deg(Math::lerp_angle(Math::deg_to_rad(stage.yaw), Math::deg_to_rad(at_ledge ? 110.0 : view_yaw), 1.0 - Math::exp(-3.0 * p_delta)));
	stage.look();
	stage.label->set_text(vformat("%s   state %s %s   %.1f m/s\n%s", match->get_clip_name(), match->get_state(), action, match->get_velocity().length(),
			demo ? "demo" : "WASD, Shift sprint, Alt walk, C crouch, Space jump, F vault, R roll, X slide, E grab / pull up, Q let go, Z / V shimmy"));
}

// A wall whose face is 0.45 m in front of the body.
void MotionMatchPlay::place_ledge() {
	ledge = true;
	Vector3 at = stage.body->get_position() + ahead(match->get_yaw()) * 0.95;
	at.y = WALL_TOP * 0.5;
	lab_box_mesh(this, Vector3(12.0, WALL_TOP, 1.0), at, lab_paint(Color(0.5, 0.42, 0.36)))->set_rotation(Vector3(0, match->get_yaw(), 0));
}

Dictionary MotionMatchPlay::keys() {
	const auto down = [](Key p_key) { return Input::get_singleton()->is_key_pressed(p_key); };
	const double angle = Math::deg_to_rad(stage.yaw); // (the camera looks from this side: forward is the other way)
	const Vector2 forward(-Math::sin(angle), -Math::cos(angle));
	const Vector2 right(forward.y, -forward.x);
	const Vector2 move = forward * ((down(KEY_W) ? 1.0 : 0.0) - (down(KEY_S) ? 1.0 : 0.0)) + right * ((down(KEY_D) ? 1.0 : 0.0) - (down(KEY_A) ? 1.0 : 0.0));
	const String gait = down(KEY_SHIFT) ? "sprint" : (down(KEY_ALT) ? "walk" : "jog");
	const std::pair<Key, const char *> actions[] = { { KEY_SPACE, "jump" }, { KEY_F, "vault" }, { KEY_R, "roll" }, { KEY_X, "slide" }, { KEY_E, match->get_state() == "ground" ? "grab" : "pullup" }, { KEY_Q, "letgo" } };
	String action;
	for (const auto &one : actions) {
		action = down(one.first) ? String(one.second) : action;
	}
	if (action == "jump" && move.length() > 0.5 && gait != "walk") {
		action = "runjump";
	}
	const bool again = action == last_action; // (a key held down acts once)
	last_action = action;
	Dictionary input;
	input["move"] = move;
	input["gait"] = gait;
	input["crouch"] = crouch;
	input["shimmy"] = (down(KEY_V) ? 1.0 : 0.0) - (down(KEY_Z) ? 1.0 : 0.0);
	input["action"] = again ? String() : action;
	return input;
}

void MotionMatchPlay::_unhandled_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && !key->is_echo() && key->get_keycode() == KEY_C) {
		crouch = !crouch;
	}
}

Dictionary MotionMatchPlay::demo_input() {
	const std::vector<Cue> &cues = demo_cues();
	while (cue + 1 < (int)cues.size() && clock >= cues[cue + 1].at) {
		cue++;
		if (cues[cue].to_ledge) {
			match->place(Vector2(8.0, 6.0), 0.0);
		}
	}
	const Cue &now = cues[cue];
	Dictionary input;
	input["move"] = now.move;
	input["gait"] = now.gait;
	input["face"] = now.face;
	input["crouch"] = now.crouch;
	input["shimmy"] = now.shimmy;
	input["action"] = cue_done == cue ? "" : now.action;
	cue_done = cue;
	return input;
}

// ---- driven by a script

namespace {
const char *const DATABASE = "E:/repo/gvhmr_work/converted/Kimodo athletic/_db/pose_search_db.json";

using Steps = std::vector<PoseSearchLab::Step>;

Steps scenario(const String &p_name) {
	const Steps locomotion = {
		{ "stand", 2.0, 0.0, 0.0, 0.0, "loco" },
		{ "walk", 3.0, 1.3, 0.0, 0.0, "loco" },
		{ "jog", 3.0, 2.5, 0.0, 0.0, "loco" },
		{ "run", 3.0, 4.0, 0.0, 0.0, "loco" },
		{ "sprint", 2.5, 6.0, 0.0, 0.0, "loco" },
		{ "slow to a walk", 2.5, 1.3, 0.0, 0.0, "loco" },
		{ "stop", 2.5, 0.0, 0.0, 0.0, "loco" },
		{ "jog, turning left", 3.5, 2.5, 0.0, 30.0, "loco" },
		{ "jog, turning right", 3.5, 2.5, 0.0, -30.0, "loco" },
		{ "run, turning left", 3.0, 4.0, 0.0, 35.0, "loco" },
		{ "stop", 2.0, 0.0, 0.0, 0.0, "loco" },
	};
	const Steps directions = {
		{ "stand", 1.5, 0.0, 0.0, 0.0, "loco" },
		{ "walk forward", 3.0, 1.3, 0.0, 0.0, "loco" },
		{ "strafe left", 3.0, 1.2, 90.0, 0.0, "loco" },
		{ "strafe right", 3.0, 1.2, -90.0, 0.0, "loco" },
		{ "walk backward", 3.0, 1.0, 180.0, 0.0, "loco" },
		{ "diagonal forward left", 3.0, 1.3, 45.0, 0.0, "loco" },
		{ "diagonal backward right", 3.0, 1.1, -135.0, 0.0, "loco" },
		{ "stop", 2.0, 0.0, 0.0, 0.0, "loco" },
	};
	const Steps crouch = {
		{ "stand", 1.5, 0.0, 0.0, 0.0, "loco" },
		{ "crouch idle", 2.0, 0.0, 0.0, 0.0, "crouch" },
		{ "crouch walk", 4.0, 1.0, 0.0, 0.0, "crouch" },
		{ "crouch idle", 1.5, 0.0, 0.0, 0.0, "crouch" },
		{ "stand up and walk", 3.0, 1.3, 0.0, 0.0, "loco" },
		{ "stop", 1.5, 0.0, 0.0, 0.0, "loco" },
	};
	const Steps actions = {
		{ "stand", 1.5, 0.0, 0.0, 0.0, "loco" },
		{ "jump (standing)", 3.0, 0.0, 0.0, 0.0, "jump" },
		{ "run", 2.5, 4.0, 0.0, 0.0, "loco" },
		{ "run jump", 4.0, 4.0, 0.0, 0.0, "runjump" },
		{ "run", 2.0, 4.0, 0.0, 0.0, "loco" },
		{ "vault", 4.0, 4.0, 0.0, 0.0, "vault" },
		{ "run", 2.0, 4.0, 0.0, 0.0, "loco" },
		{ "stop", 2.0, 0.0, 0.0, 0.0, "loco" },
	};
	const Steps parkour = {
		{ "stand", 1.5, 0.0, 0.0, 0.0, "loco" },
		{ "run", 2.0, 4.0, 0.0, 0.0, "loco" },
		{ "vault (low)", 3.0, 4.0, 0.0, 0.0, "vault", 3.5 },
		{ "run", 2.0, 4.0, 0.0, 0.0, "loco" },
		{ "roll", 3.0, 4.0, 0.0, 0.0, "roll", 3.0 },
		{ "run", 2.0, 4.0, 0.0, 0.0, "loco" },
		{ "slide", 3.0, 4.0, 0.0, 0.0, "slide", 5.0 },
		{ "stop", 2.0, 0.0, 0.0, 0.0, "loco" },
		{ "grab the ledge", 3.0, 0.0, 0.0, 0.0, "hang_enter" },
		{ "hang", 3.0, 0.0, 0.0, 0.0, "hang" },
		{ "shimmy left", 3.0, 0.15, 90.0, 0.0, "hang" },
		{ "shimmy right", 3.0, 0.15, -90.0, 0.0, "hang" },
		{ "hang", 2.0, 0.0, 0.0, 0.0, "hang" },
		{ "pull up", 3.5, 0.0, 0.0, 0.0, "pullup" },
		{ "stand", 2.0, 0.0, 0.0, 0.0, "loco" },
		{ "ladder up", 3.0, 0.0, 0.0, 0.0, "ladder_up" },
		{ "land", 2.5, 0.0, 0.0, 0.0, "land" },
		{ "stand", 1.5, 0.0, 0.0, 0.0, "loco" },
	};
	if (p_name == "all") {
		Steps all;
		for (const Steps *part : { &locomotion, &directions, &crouch, &actions, &parkour }) {
			all.insert(all.end(), part->begin(), part->end());
		}
		return all;
	}
	return p_name == "directions" ? directions : (p_name == "crouch" ? crouch : (p_name == "actions" ? actions : (p_name == "parkour" ? parkour : locomotion)));
}
} // namespace

void PoseSearchLab::_ready() {
	fast = options.text("fast") == "1";
	spin = options.number("spin", 0.0);
	velocity_halflife = options.number("vhl", 0.08);
	yaw_halflife = options.number("yhl", 0.2);
	stage.build(this, 26);
	stage.yaw = options.number("yaw", 25.0);
	stage.distance = options.number("dist", 5.5);
	feet[0] = stage.skeleton->find_bone(stage.roles["LeftFoot"]);
	feet[1] = stage.skeleton->find_bone(stage.roles["RightFoot"]);
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_size(Vector2(200.0, 200.0));
	lab_mesh(this, plane, Vector3(), lab_paint(Color(0.62, 0.62, 0.64)));
	const Ref<StandardMaterial3D> red = lab_paint(Color(0.9, 0.25, 0.2)), blue = lab_paint(Color(0.25, 0.3, 0.8));
	for (int x = -8; x <= 8; x++) { // a post every 5 m, the red one where it starts
		for (int z = -8; z <= 8; z++) {
			Ref<CylinderMesh> post;
			post.instantiate();
			post->set_top_radius(0.03);
			post->set_bottom_radius(0.03);
			post->set_height(x % 2 == 0 && z % 2 == 0 ? 0.5 : 0.25);
			lab_mesh(this, post, Vector3(x * 5.0, post->get_height() * 0.5, z * 5.0), x == 0 && z == 0 ? red : blue);
		}
	}
	const uint64_t started = Time::get_singleton()->get_ticks_msec();
	if (!build_database()) {
		get_tree()->quit(1);
		return;
	}
	UtilityFunctions::print(vformat("PSLAB database: %s in %d ms", database->get_stats(), Time::get_singleton()->get_ticks_msec() - started));
	for (const char *group : { "pose", "pose_velocity", "velocity", "trajectory", "heading" }) {
		const String option = String("w_") + group;
		if (options.has(option)) {
			database->set_group_weight(group, options.number(option, 0.0));
		}
	}
	matcher.instantiate();
	matcher->set_database(database);
	matcher->set_search_interval(options.number("interval", 0.1));
	matcher->set_blend_time(options.number("blend", 0.2));
	matcher->set_switch_margin(options.number("margin", 0.4));
	matcher->set_continue_bias(options.number("bias", 0.15));
	matcher->set_tags({ "loco" });
	matcher->start(options.text("start", "Idle_Athletic"), 0.0);
	steps = scenario(options.text("scenario"));
	begin_step(0);
	if (fast) {
		for (int guard = 0; step < steps.size() && guard < 60 * 400; guard++) {
			advance(1.0 / 60.0);
		}
		report();
		get_tree()->quit();
	}
}

// The clips the manifest lists: [{name, file (an SMPL-X json) or catalog (a clip of the pack), loop, tags, bias, hands}], retargeted with their travel kept.
bool PoseSearchLab::build_database() {
	const String path = options.text("db", DATABASE);
	if (!FileAccess::file_exists(path)) {
		UtilityFunctions::push_error("no database manifest at ", path);
		return false;
	}
	database.instantiate();
	if (database->setup(stage.skeleton, stage.roles) != OK) {
		return false;
	}
	const Array manifest = JSON::parse_string(FileAccess::get_file_as_string(path));
	const Array catalog = GvhmrPack::catalog();
	for (int i = 0; i < manifest.size(); i++) {
		const Dictionary entry = manifest[i];
		String file = entry["file"];
		if (!file.is_absolute_path()) {
			file = path.get_base_dir().path_join(file);
		}
		bool loop = entry.get("loop", false);
		Dictionary how;
		how["inplace"] = false;
		how["hands"] = String(entry.get("hands", "relaxed"));
		how["force_loop"] = loop;
		how["knee_alignment"] = 0.0;
		for (int k = 0; entry.has("catalog") && k < catalog.size(); k++) { // (made as the game plays it, in place: the game drives the body)
			const Dictionary one = catalog[k];
			if (String(one["name"]) == String(entry["catalog"])) {
				how = GvhmrPack::options_of(one);
				loop = one.get("loop", false);
			}
		}
		const Ref<Animation> clip = GvhmrPack::retarget(file, stage.skeleton, stage.roles, how);
		clip->set_loop_mode(loop ? Animation::LOOP_LINEAR : Animation::LOOP_NONE);
		database->add_clip(entry["name"], clip, loop, PackedStringArray(entry.get("tags", Array::make("loco"))), entry.get("bias", 0.0));
	}
	database->build();
	return database->get_clip_count() > 0;
}

void PoseSearchLab::begin_step(size_t p_step) {
	step = p_step;
	step_time = 0.0;
	if (step >= steps.size()) {
		return;
	}
	const Step &now = steps[step];
	matcher->set_tags({ now.tag });
	UtilityFunctions::print(vformat("PSLAB step %d: %s (%.1f m/s, move %+.0f deg, turn %+.0f deg/s, tags [\"%s\"])", (int)step, now.name, now.speed, now.direction, now.turn, now.tag));
}

void PoseSearchLab::_physics_process(double p_delta) {
	if (fast || matcher.is_null()) {
		return;
	}
	advance(p_delta);
	stage.yaw += spin * p_delta;
	stage.look();
}

void PoseSearchLab::advance(double p_delta) {
	if (step >= steps.size()) {
		return;
	}
	const Step &now = steps[step];
	step_time += p_delta;
	time += p_delta;
	heading += Math::deg_to_rad(now.turn) * p_delta;
	const double toward = heading + Math::deg_to_rad(now.direction);
	const Vector2 wanted = Vector2(Math::sin(toward), Math::cos(toward)) * now.speed;
	position += Vector2(Math::sin(yaw), Math::cos(yaw)) * now.drive * p_delta;
	const Dictionary result = matcher->update(p_delta, database->predict_trajectory(velocity, wanted, yaw, heading, velocity_halflife, yaw_halflife));
	if (result.is_empty()) {
		return;
	}
	if (result.has("search_best") && options.list("debug").has(itos(step))) {
		UtilityFunctions::print(vformat("PSLAB search t=%.2f step %s playing %s (%.2f) best %.2f -> %s @ %.2f", time, now.name, result["clip"], result["search_playing"], result["search_best"], result["search_clip"], result["search_time"]));
	}
	const Vector2 root = result["root"]; // in the body's frame
	const Vector2 moved(root.x * Math::cos(yaw) + root.y * Math::sin(yaw), -root.x * Math::sin(yaw) + root.y * Math::cos(yaw));
	position += moved;
	yaw += double(result["yaw"]);
	velocity = moved / p_delta;
	stage.body->set_position(Vector3(position.x, 0.0, position.y));
	stage.body->set_rotation(Vector3(0, yaw, 0));
	matcher->apply_pose(stage.skeleton);
	for (int side = 0; side < 2; side++) {
		const Vector3 at = stage.skeleton->get_global_transform().xform(stage.skeleton->get_bone_global_pose(feet[side]).origin);
		if (time > 1.0) {
			contacts.push_back({ at.y, Vector2(at.x - feet_before[side].x, at.z - feet_before[side].z).length() / p_delta });
		}
		feet_before[side] = at;
	}
	sampled += p_delta;
	if (sampled >= 0.1) {
		sampled = 0.0;
		samples.push_back({ time, velocity.length(), result["clip"] });
	}
	stage.label->set_text(vformat("%s   wanted %.1f m/s   moving %.1f m/s\n%s  t=%.2f  switches %d", now.name, now.speed, velocity.length(), matcher->get_clip_name(), matcher->get_time(), matcher->get_switch_count()));
	if (step_time >= now.seconds) {
		begin_step(step + 1);
	}
}

// Per step, the real speed over its second half against the wanted one and the clips it used; then how fast the planted feet slide.
void PoseSearchLab::report() const {
	UtilityFunctions::print(vformat("PSLAB trace: %d samples, %d switches, end at (%.1f, %.1f) yaw %.0f deg", (int)samples.size(), matcher->get_switch_count(), position.x, position.y, Math::rad_to_deg(yaw)));
	double end = 0.0, error = 0.0;
	for (const Step &one : steps) {
		const double from = end + one.seconds * 0.5;
		end += one.seconds;
		double sum = 0.0;
		int count = 0;
		Dictionary clips;
		for (const Sample &sample : samples) {
			if (sample.time >= from && sample.time <= end) {
				sum += sample.speed;
				count++;
				clips[sample.clip] = (int)clips.get(sample.clip, 0) + 1;
			}
		}
		const double mean = sum / MAX(count, 1);
		error += Math::abs(mean - one.speed);
		UtilityFunctions::print(vformat("PSLAB step '%s': wanted %.1f m/s, moving %.2f m/s (second half), clips %s", one.name, one.speed, mean, clips));
	}
	Dictionary clip_time;
	for (const Sample &sample : samples) {
		clip_time[sample.clip] = double(clip_time.get(sample.clip, 0.0)) + 0.1;
	}
	UtilityFunctions::print("PSLAB clip time: ", clip_time);
	double floor = 1e9, skate = 0.0;
	for (const Contact &contact : contacts) {
		floor = MIN(floor, contact.height);
	}
	int planted = 0;
	for (const Contact &contact : contacts) {
		if (contact.height < floor + 0.04) {
			skate += contact.speed;
			planted++;
		}
	}
	UtilityFunctions::print(vformat("PSLAB foot contact: %d of %d foot-steps, mean planted foot speed %.2f m/s (floor at %.3f)", planted, (int)contacts.size(), skate / MAX(planted, 1), floor));
	UtilityFunctions::print(vformat("PSLAB score: speed error %.3f m/s, switches %d", error / MAX((int)steps.size(), 1), matcher->get_switch_count()));
}

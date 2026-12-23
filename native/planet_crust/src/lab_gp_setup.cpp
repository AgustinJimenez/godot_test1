// LabGeneralPlayground, the acceptance scene of the v2 foot IK: flat, ramps 15/30/45 deg, three staircases. F6 toggles it. Headless `-- --foot-ik-v2-check`
// (and other flags) walk / replay it and grade it. This file: what is built when the scene starts, the ragdoll stations, the terrain and the player's setup.

#include "character_store_native.h"
#include "climb_faces_native.h"
#include "foot_ik_modifier_native.h"
#include "foot_ik_v2_install_native.h"
#include "human_avatar_native.h"
#include "lab_foot_probe_native.h"
#include "lab_gp_common.h"
#include "lab_ik_tune_panel_native.h"
#include "lab_station_native.h"
#include "player_pose_native.h"
#include "player_stair_clips_native.h"

#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/box_shape3d.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_action.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/scene_tree_timer.hpp>
#include <godot_cpp/classes/skeleton_modifier3d.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;
using namespace godot::gp;

namespace {
const char *TRACE_PATH = "user://foot_ik_v2.jsonl";
const char *CHECK_TRACE_PATH = "user://foot_ik_v2_check.jsonl"; // headless checks write here so they can never overwrite a live session's trace
const int TRACE_MAX_LINES = 2000;
// The ragdoll stations sit far out on the big floor (340 x 240 m) so their ragdolls cost nothing where the foot IK is being tuned.
const Vector3 STUN_POS(62.0, 0.0, 55.0), DROPS_POS(100.0, 0.0, 70.0), HITS_POS(100.0, 0.0, 10.0);
const Vector3 MAIN_PAD_POS(3.0, 0.0, 9.0); // the pad in the main area that takes the character to the ragdoll area: 8 m ahead of the spawn point
const Vector3 RAGDOLL_PAD_POS(90.0, 0.0, 42.0); // the pad in the ragdoll area that brings it back
const double STATION_BUILD_RADIUS = 80.0; // the stations are built (their dummies are whole characters) only when the lab character comes this near
const Vector3 STATION_CENTRE(25.0, 0.0, 0.0); // from a station's origin: about the middle of its dummies
} // namespace

LabGeneralPlayground::LabGeneralPlayground() {
	_look_limit = LOOK_PLANTED_FAIL;
	_pelvis_limit = (double)INFINITY;
	_drift_limit = (double)INFINITY;
	_float_limit = TIP_FLOAT_LIMIT;
	_walk_frames = WALK_FRAMES;
}

void LabGeneralPlayground::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_player"), &LabGeneralPlayground::get_player);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "player", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_player");
	ClassDB::bind_method(D_METHOD("get_v2"), &LabGeneralPlayground::get_v2);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_v2", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_v2");
	ClassDB::bind_method(D_METHOD("get_finished"), &LabGeneralPlayground::get_finished);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_finished", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_finished");
	ClassDB::bind_method(D_METHOD("get_sole_lines"), &LabGeneralPlayground::get_sole_lines);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_sole_lines", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_sole_lines");
	ClassDB::bind_method(D_METHOD("get_sole_line_material"), &LabGeneralPlayground::get_sole_line_material);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_sole_line_material", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_sole_line_material");
	ClassDB::bind_method(D_METHOD("get_tip_material_touch"), &LabGeneralPlayground::get_tip_material_touch);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_tip_material_touch", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_tip_material_touch");
	ClassDB::bind_method(D_METHOD("get_tip_material_air"), &LabGeneralPlayground::get_tip_material_air);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_tip_material_air", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_tip_material_air");
	ClassDB::bind_method(D_METHOD("get_side_material"), &LabGeneralPlayground::get_side_material);
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_side_material", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_side_material");
	ClassDB::bind_method(D_METHOD("_pub", "bone"), &LabGeneralPlayground::pub);
	ClassDB::bind_method(D_METHOD("_update_side_cam"), &LabGeneralPlayground::update_side_cam);
	ClassDB::bind_method(D_METHOD("_build_toe_spheres"), &LabGeneralPlayground::build_toe_spheres);
	ClassDB::bind_method(D_METHOD("_update_toe_spheres"), &LabGeneralPlayground::update_toe_spheres);
	ClassDB::bind_method(D_METHOD("_rel", "side", "key", "raw"), &LabGeneralPlayground::rel);
	ClassDB::bind_method(D_METHOD("_edge_points", "side"), &LabGeneralPlayground::edge_points);
	ClassDB::bind_method(D_METHOD("_edge_clearance", "point"), &LabGeneralPlayground::edge_clearance);
	ClassDB::bind_method(D_METHOD("_mesh_clearance", "side"), &LabGeneralPlayground::mesh_clearance);
	ClassDB::bind_method(D_METHOD("_heel_clearance", "side"), &LabGeneralPlayground::heel_clearance);
	ClassDB::bind_method(D_METHOD("_tip_state", "side"), &LabGeneralPlayground::tip_state);
}

// --- shared helpers ---

PackedStringArray LabGeneralPlayground::user_args() const {
	return script("session")->call("user_args");
}

bool LabGeneralPlayground::has_arg(const char *p_flag) const {
	return user_args().has(p_flag);
}

Ref<Script> LabGeneralPlayground::script(const char *p_name) const {
	return ResourceLoader::get_singleton()->load(String("res://tests/manual/foot_ik_v2/foot_ik_v2_") + String(p_name) + String(".gd"));
}

Skeleton3D *LabGeneralPlayground::skeleton() const {
	return Object::cast_to<Skeleton3D>((Object *)player->get("skeleton"));
}

Object *LabGeneralPlayground::body() const {
	return player->get("body");
}

Node *LabGeneralPlayground::profile() const {
	return get_node_or_null(NodePath("/root/PlayerProfile"));
}

Vector3 LabGeneralPlayground::velocity() const {
	return player->get("velocity");
}

double LabGeneralPlayground::flat_speed() const {
	const Vector3 v = velocity();
	return Vector2(v.x, v.z).length();
}

int LabGeneralPlayground::find_bone(const char *p_role) const {
	return skeleton()->find_bone(body()->call("resolve_bone_name", StringName(p_role)));
}

Dictionary LabGeneralPlayground::leg(const StringName &p_side) const {
	return ((Dictionary)_v2->get("_legs")).get(p_side, Dictionary());
}

Variant LabGeneralPlayground::dbg(const char *p_property, const StringName &p_side, const Variant &p_default) const {
	return ((Dictionary)_v2->get(p_property)).get(p_side, p_default);
}

// --- setup ---

// The game plays the experiment walk (PlayerTempWalk, the Mixamo clip) in a window but the real UAL walk headless; `--temp-walk` makes a headless run use the
// walk the player actually sees (found by recording the suite in a window: the left leg shook there and every headless check passed).
void LabGeneralPlayground::_enter_tree() {
	PlayerTempWalk::set_use_in_headless(has_arg("--temp-walk"));
	use_parametric_human();
}

// Run by hand (no check flag), the player is the parametric human the game uses (task 106): the character saved by the editor (the profile's, else the first one
// in user://characters, else the editor's default male). The checks keep the stock character (their numbers were measured on it); `--stock-character` keeps it by
// hand too. The player is built in its own _ready, after this.
void LabGeneralPlayground::use_parametric_human() {
	const PackedStringArray args = user_args();
	if (args.has("--stock-character")) {
		return;
	}
	for (const String &arg : args) {
		if (arg.contains("check") && !args.has("--saved-character")) { // (--saved-character: watch a check with the saved character)
			return;
		}
	}
	Node *player_profile = profile();
	String saved = player_profile->get("human_character");
	if (saved.is_empty()) {
		const PackedStringArray names = CharacterStore::list_characters("user://characters");
		saved = names.is_empty() ? String() : names[0];
	}
	if (!saved.is_empty()) {
		_profile_character_before = player_profile->get("human_character");
		player_profile->set("human_character", saved); // (the variable only: nothing is written to the profile file)
		_restore_profile_character = true;
		return;
	}
	Node *found = find_child("Player", true, false);
	Node *player_body = found != nullptr ? found->find_child("PlayerBody", true, false) : nullptr;
	if (player_body == nullptr && found != nullptr && found->get_script().get_type() != Variant::NIL && found->get("_avatar").get_type() != Variant::NIL) {
		player_body = found;
	}
	if (player_body != nullptr && player_body->is_class("PlayerBody")) { // (the editor's default: the villager clothes, simulated)
		Dictionary state;
		state["gender"] = "male";
		state["clothes"] = "villager";
		player_body->set("_avatar", HumanAvatar::build(state, 1, player_body->get("simulate_avatar_cloth")));
	}
}

// The ragdoll stations are built at once in the checks; in the lab, when the character comes near.
void LabGeneralPlayground::add_station(Node3D *p_station) {
	if ((bool)p_station->get("staggered")) {
		_pending_stations.append(p_station);
	} else {
		add_child(p_station);
		_ragdoll_stations.append(p_station);
	}
}

// The stations are switched off (no animation, IK or physics, nothing drawn) while the character is far from them, and on when it comes near (10 m of margin before
// they switch off again, so standing at the edge does not flicker). A station in the middle of a fall or a hit is let finish.
void LabGeneralPlayground::update_station_activity() {
	const Array pending = _pending_stations.duplicate();
	for (int i = 0; i < pending.size(); ++i) {
		Node3D *station = Object::cast_to<Node3D>((Object *)pending[i]);
		if (_lab_player != nullptr && _lab_player->get_global_position().distance_to(station->get_position() + STATION_CENTRE) <= STATION_BUILD_RADIUS) {
			_pending_stations.erase(station);
			add_child(station); // (its dummies are made one after the other from here: staggered)
			station->set("watch", _lab_player);
			_ragdoll_stations.append(station);
		}
	}
	for (int i = 0; i < _ragdoll_stations.size(); ++i) {
		LabDummyStation *station = Object::cast_to<LabDummyStation>((Object *)_ragdoll_stations[i]);
		if (station->get_watch() == nullptr) {
			continue;
		}
		const bool awake = station->get_process_mode() != Node::PROCESS_MODE_DISABLED;
		if (!awake && (bool)station->call("_watched_near", 0.0)) {
			station->set_active(true);
		} else if (awake && !(bool)station->call("_watched_near", 10.0) && !station->is_busy()) {
			station->set_active(false);
		}
	}
}

// Two pads to walk between the main area and the ragdoll area (not in the checks: they put the character where they need it).
void LabGeneralPlayground::add_teleport_pads() {
	for (const String &arg : user_args()) {
		if (arg.contains("check")) {
			return;
		}
	}
	LabTeleportPad *to_ragdoll = memnew(LabTeleportPad);
	to_ragdoll->set_label_text("RAGDOLL AREA  >>");
	to_ragdoll->set_color(Color(1.0, 0.45, 0.2));
	to_ragdoll->set_position(MAIN_PAD_POS);
	LabTeleportPad *back = memnew(LabTeleportPad);
	back->set_label_text("<<  BACK TO THE MAIN AREA");
	back->set_color(Color(0.2, 0.85, 1.0));
	back->set_position(RAGDOLL_PAD_POS);
	to_ragdoll->set_target(back);
	back->set_target(to_ragdoll);
	add_child(to_ragdoll);
	add_child(back);
}

void LabGeneralPlayground::add_tune_panel() {
	add_child(memnew(LabIkTunePanel));
}

void LabGeneralPlayground::setup_stations(const String &p_character) {
	const PackedStringArray args = user_args();
	// platforms with sliding pillars and a sweeper bar: a hit stuns the character (ragdoll), then it gets up (--spawn=stun, --stun-check)
	_stun_course = memnew(LabStunCourse);
	_stun_course->set_position(STUN_POS);
	_stun_course->set_checking(args.has("--stun-check"));
	add_child(_stun_course);
	bool other_check = false; // (the other checks must not share the lab with four falling dummies: each Player records its own trace)
	for (const String &arg : args) {
		if (arg.contains("check") && arg != "--dummy-check" && arg != "--hit-check") {
			other_check = true;
		}
	}
	const bool hit_only = args.has("--hit-check"); // (the hit-reaction check runs the lab without the dummy drops, and the dummy-drop check without the hit reactions)
	if (!other_check && !hit_only) { // four stations where dummy characters fall in a loop; --dummy-check judges it
		LabDummyDrops *drops = memnew(LabDummyDrops);
		drops->set_position(DROPS_POS);
		drops->set_checking(args.has("--dummy-check"));
		drops->set_character(p_character);
		drops->set_staggered(!drops->get_checking()); // (the dummies are built one per frame while you already play)
		add_station(drops);
	}
	if (!other_check && !args.has("--dummy-check")) { // boxes, cars and big enemies hit dummies, and a launch pad throws one into crates; --hit-check judges it
		LabHitReactions *hits = memnew(LabHitReactions);
		hits->set_position(HITS_POS);
		hits->set_checking(args.has("--hit-check"));
		hits->set_character(p_character);
		hits->set_staggered(!hits->get_checking());
		add_station(hits);
	}
}

void LabGeneralPlayground::read_flags() {
	const PackedStringArray args = user_args();
	Engine *engine = Engine::get_singleton();
	engine->set_physics_ticks_per_second(60);
	for (const String &arg : args) { // physics tick rate other than the project's 60
		if (arg.begins_with("--ticks=")) {
			engine->set_physics_ticks_per_second(arg.trim_prefix("--ticks=").to_int());
		}
	}
	_checking = args.has("--foot-ik-v2-check");
	for (const String &arg : args) {
		if (arg.begins_with("--check-frames=")) {
			_walk_frames = std::max<int64_t>(arg.trim_prefix("--check-frames=").to_int(), 1);
		}
	}
	for (const String &arg : args) { // --spot=N: walk only that surface of the flat/ramp/stair check; --spot-loop: again and again (to watch it)
		if (arg.begins_with("--spot=")) {
			_only_spot = Math::clamp<int64_t>(arg.trim_prefix("--spot=").to_int(), 0, SPOT_COUNT - 1);
			_spot = _only_spot;
		}
	}
	_spot_loop = args.has("--spot-loop");
	_spot_down = args.has("--spot-down");
	_step_log = args.has("--log-steps");
	for (const String &arg : args) {
		if (arg.begins_with("--ramp-index=")) {
			_ramp_index_given = true;
			_ramp_index = Math::clamp<int64_t>(arg.trim_prefix("--ramp-index=").to_int(), 0, 2);
		}
	}
	_idle_checking = args.has("--foot-ik-v2-idle-check");
	_ramp_checking = _idle_checking || args.has("--foot-ik-v2-ramp-check");
}

void LabGeneralPlayground::setup_replay() {
	const PackedStringArray args = user_args();
	if (!_idle_checking) {
		_replay = ramp_replay();
		_start = Vector3(REPLAY_START_X_OFFSET, REPLAY_START_Z, REPLAY_YAW_DEG);
		return;
	}
	_replay = idle_replay(args.has("--hop-ramp2"));
	_start = Vector3(IDLE_START_X_OFFSET, IDLE_START_Z, IDLE_YAW_DEG);
	_float_limit = IDLE_FLOAT_LIMIT;
	_from_floor = true;
	if (args.has("--start-on-ramp")) { // a steep ramp cannot be jumped onto from the floor: start on it (x -5.6, z -0.134)
		_from_floor = false;
		_start = Vector3(2.4, IDLE_START_Z, IDLE_YAW_DEG);
	}
	for (const String &arg : args) {
		if (arg.begins_with("--start-yaw=")) { // face another way at the start (across or up the ramp)
			_start.z = arg.trim_prefix("--start-yaw=").to_float();
		}
	}
	if (args.has("--uphill")) { // facing UP the slope: the rear foot's floor is far below the flat-ground stance
		_from_floor = false;
		_start = Vector3(2.4, IDLE_START_Z, -7.9);
		Dictionary uphill = replay_step("idle_uphill", Vector2(), 450);
		uphill["grade"] = true;
		_replay = Array::make(uphill);
	}
	if (args.has("--jump-turn")) {
		_replay = jump_turn_replay();
		_from_floor = true;
		_start = Vector3(IDLE_START_X_OFFSET, 6.0, 0.0);
	}
	if (args.has("--sprint-slope")) {
		_replay = sprint_slope_replay();
		_from_floor = false;
		if (!_ramp_index_given) {
			_ramp_index = 1;
		}
		_start = Vector3(2.4, 1.8, 0.0);
	}
	if (args.has("--crouch-ramp")) {
		_replay = crouch_replay();
		_from_floor = args.has("--on-floor");
		if (!_ramp_index_given) {
			_ramp_index = 2;
		}
		_start = Vector3(_from_floor ? IDLE_START_X_OFFSET : 2.4, 0.4, 0.0);
	}
	if (args.has("--turn-ramp")) {
		_replay = args.has("--turn-fast") ? turn_fast_replay() : (args.has("--turn-crouch") ? turn_crouch_replay() : turn_ramp_replay());
		_from_floor = args.has("--on-floor");
		if (!_ramp_index_given) {
			_ramp_index = 1;
		}
		_start = Vector3(_from_floor ? 4.0 : 0.0, 0.4, 0.0); // (the middle of the ramp, or of the floor between two ramps: the pin wants flat ground all round)
	}
	if (args.has("--turn-clips")) {
		_replay = turn_clips_replay();
		_from_floor = !_ramp_index_given;
		_start = Vector3(_from_floor ? IDLE_START_X_OFFSET : 2.4, 0.4, 0.0);
	}
	if (args.has("--turn-after-stop")) {
		_replay = turn_after_stop_replay();
		_from_floor = true;
		_ramp_index = 1;
		_start = Vector3(4.0, 3.0, 0.0);
	}
	if (args.has("--look-sides")) {
		for (const String &arg : args) {
			if (arg.begins_with("--look-limit=")) { // the strafe checks of the suite: the measured worst, so it cannot get worse
				_look_limit = arg.trim_prefix("--look-limit=").to_float();
			}
		}
		_replay = look_sides_replay();
		const double diagonal = args.has("--look-diag") ? -0.7071 : (args.has("--look-diag-back") ? 0.7071 : 0.0);
		if (diagonal != 0.0) { // the same replay with every sideways step walked as a diagonal (forward or backward component)
			for (int i = 0; i < _replay.size(); ++i) {
				Dictionary look_step = _replay[i];
				const Vector2 input = look_step["input"];
				if (input.x != 0.0) {
					look_step["input"] = Vector2(Math::sign((double)input.x) * 0.7071, diagonal);
				}
			}
		}
		_look_sides = true;
		_float_limit = (double)INFINITY; // (the planted-foot hang is this test's criterion; the generic toe-float limit would judge the same frames twice)
		_from_floor = args.has("--on-floor");
		_start = Vector3(_from_floor ? IDLE_START_X_OFFSET : 2.4, 0.9, 90.0);
	}
	if (args.has("--jump45")) {
		if (!_ramp_index_given) {
			_ramp_index = 2; // 45 degrees unless a ramp was asked for
		}
		_from_floor = false;
		_start = Vector3(2.4, IDLE_START_Z, 95.1);
		_replay = jump_replay();
	}
	if (args.has("--stairs")) { // idle on the 0.10 m stairs, shoe tip against the next riser (heel used to float)
		_stairs_start = true;
		Dictionary idle = replay_step("idle_stairs", Vector2(), 300);
		idle["grade"] = true;
		_replay = Array::make(idle);
	}
	if (args.has("--jump-stairs")) { // jump forward from step 3 and land higher up; the standing pose after it is graded
		_stairs_start = true;
		Dictionary settle = replay_step("idle_settle", Vector2(), 30);
		settle["grade"] = false;
		Dictionary jump = replay_step("jump", Vector2(0.0, -1.0), 60);
		jump["jump"] = true;
		jump["grade"] = false;
		Dictionary after = replay_step("idle_after", Vector2(), 240);
		after["grade"] = true;
		_replay = Array::make(settle, jump, after);
	}
	for (const String &arg : args) {
		if (arg.begins_with("--stairs-walk=")) { // one continuous walk up a staircase (0 = 0.10 m, 1 = 0.20 m, 2 = 0.35 m)
			_stairs_walk_lane = 4 + arg.trim_prefix("--stairs-walk=").to_int();
			_replay = script("stairs_walk")->call("replay", arg.get_slice(":", 1), arg.get_slice(":", 2).to_float());
		}
		if (arg.begins_with("--walk-frames=") && _stairs_walk_lane >= 0) { // longer walk (for a video)
			Dictionary last = _replay[_replay.size() - 1];
			last["frames"] = arg.trim_prefix("--walk-frames=").to_int();
		}
		if (arg.begins_with("--walk-speed=")) { // walk at X m/s, clip at normal playback
			player->set("stair_walk_speed_scale", 1.0);
			player->set("walk_speed", arg.trim_prefix("--walk-speed=").to_float());
		}
		if (arg.begins_with("--stairs-turn=")) { // yaw sweep in place: `=dz` m along the treads, `:x`
			_stairs_start = true;
			const PackedStringArray at = arg.trim_prefix("--stairs-turn=").split(":");
			const Ref<Script> turn = script("turn_check");
			const Dictionary constants = turn->get_script_constant_map();
			_stairs_z += at[0].to_float();
			_stairs_x = at.size() > 1 ? (double)at[1].to_float() : _stairs_x;
			const double yaw = at.size() > 2 ? (double)at[2].to_float() : (double)constants["START_YAW_DEG"];
			_foot_step_limit = constants["FOOT_STEP_LIMIT"];
			const String mode = at.size() > 3 ? at[3] : String(); // :quick = fuzz, :hold = stand
			_fuzz = mode == "quick";
			_replay = turn->call("replay", yaw, mode);
		}
	}
	if (args.has("--stairs-edge")) { // stairs' right edge, one foot on step 3, the other off the side over the floor 0.38 m down
		_stairs_start = true;
		_stairs_x = 1.42;
		_float_limit = STAIRS_EDGE_FLOAT_LIMIT;
		Dictionary edge = replay_step("idle_edge", Vector2(), 300);
		edge["grade"] = true;
		_replay = Array::make(edge);
	}
}

void LabGeneralPlayground::start_modifier() {
	const PackedStringArray args = user_args();
	Skeleton3D *bones = skeleton();
	// Bisect switch: `--disable-modifier=<NodeName>` turns one existing skeleton modifier off.
	for (int i = 0; i < bones->get_child_count(); ++i) {
		SkeletonModifier3D *child = Object::cast_to<SkeletonModifier3D>(bones->get_child(i));
		if (child != nullptr) {
			UtilityFunctions::print(vformat("[modifier] %s %s active=%s", child->get_name(), child->get_class(), child->is_active()));
			if (args.has(vformat("--disable-modifier=%s", child->get_name()))) {
				child->set_active(false);
			}
		}
	}
	_v2 = FootIKV2InstallNative::install(Object::cast_to<Node>(body()), bones);
	LabJointFlash *flash = memnew(LabJointFlash); // red flash on a joint snap
	add_child(flash->setup(_v2, bones));
	for (const String &arg : args) { // (`--joint-log`: every joint of the final pose watched for a snap, `=trace` also writes user://skeleton_joints.jsonl)
		if (arg == "--joint-log" || arg == "--joint-log=trace") {
			const Ref<Script> recorder = ResourceLoader::get_singleton()->load("res://tests/manual/animation/skeleton_joint_recorder.gd");
			Object *made = recorder->call("new");
			add_child(Object::cast_to<Node>((Object *)made->call("setup", bones, "foot_ik_v2_lab", arg == "--joint-log=trace", body()->get("anim_player"))));
		}
	}
	_v2->set("enabled", !args.has("--foot-ik-v2-off"));
	if (args.has("--foot-lock")) {
		_v2->set("foot_lock", true);
	}
	if (args.has("--foot-ik-v2-no-pelvis-drop")) {
		_v2->set("max_pelvis_drop", 0.0);
	}
	const char *switches[][2] = { { "--foot-ik-v2-jump-not-moving", "jump_counts_as_moving" }, { "--foot-ik-v2-no-reach-when-still", "reach_when_still" },
		{ "--foot-ik-v2-no-support-snap", "support_snap" }, { "--foot-ik-v2-no-body-smooth", "body_smooth" }, { "--foot-ik-v2-no-ground-filter", "ground_filter" },
		{ "--foot-ik-v2-no-plant-fade", "plant_fade" }, { "--foot-ik-v2-no-reach-when-moving", "reach_when_moving" } };
	for (const auto &entry : switches) {
		if (args.has(entry[0])) {
			_v2->set(entry[1], false);
		}
	}
	if (args.has("--foot-ik-v2-perf")) {
		FootIKV2Debug::set_enabled(true);
	}
	add_child(Object::cast_to<Node>((Object *)script("perf_probe")->call("new"))); // no-op unless FOOT_IK_V2_PERF_LOG=1 or --foot-ik-v2-perf
}

void LabGeneralPlayground::_ready() {
	player = Object::cast_to<Node3D>(get_node_or_null(NodePath("Player")));
	const PackedStringArray args = user_args();
	if (args.has("--ik-tune")) { // (after the lab has built its nodes: the panel is the last node, its tick runs last)
		get_tree()->create_timer(0.0)->connect("timeout", callable_mp(this, &LabGeneralPlayground::add_tune_panel));
	}
	const String lab_character = profile()->get("human_character"); // (the dummies are built as the same character as the lab's own player)
	if (_restore_profile_character) {
		profile()->set("human_character", _profile_character_before);
	}
	build_terrain();
	setup_stations(lab_character);
	add_teleport_pads();
	read_flags();
	setup_replay();
	start_modifier();
	_mode = _ramp_checking ? "ramp_check" : (_checking ? "forward_check" : "live");
	_run_id = vformat("%s_%d", Time::get_singleton()->get_datetime_string_from_system(false, true).replace(" ", "T"), (int64_t)Time::get_singleton()->get_ticks_msec());
	// a headless run must never overwrite a real live session's trace
	const bool live = _mode == "live" && DisplayServer::get_singleton()->get_name() != "headless";
	_probe = memnew(LabFootProbe);
	add_child(_probe);
	_probe->setup(player, _v2, live ? TRACE_PATH : CHECK_TRACE_PATH, TRACE_MAX_LINES, _run_id, _mode);
	_probe->set_step_log(_step_log);
	player->set("floor_max_angle", Math::deg_to_rad(60.0)); // 45 deg sits on the steepest test ramp
	for (const String &arg : args) { // --body-scale=1.15: a taller (or 0.85: a shorter) character, to see the IK on other leg lengths
		if (arg.begins_with("--body-scale=")) {
			Object::cast_to<Node3D>(body())->set_scale(Vector3(1, 1, 1) * (real_t)arg.trim_prefix("--body-scale=").to_float());
		}
	}
	if (_ramp_checking) {
		place_on_ramp();
		return;
	}
	if (_checking) {
		move_to_spot(_spot);
		if (DisplayServer::get_singleton()->get_name() != "headless") {
			build_toe_spheres(); // watched in a window: a green/red sphere on each heel and toe tip (green = touching the surface)
		}
		return;
	}
	_stun_course->set_player(player);
	bool any_check = false;
	for (const String &arg : args) {
		any_check = any_check || arg.contains("check");
	}
	if (!any_check) { // (the checks run every station whatever the character does)
		for (int i = 0; i < _ragdoll_stations.size(); ++i) {
			Object::cast_to<Node>((Object *)_ragdoll_stations[i])->set("watch", player); // (they only start a fall or a hit while the character is near)
		}
		_lab_player = player;
		update_station_activity();
	}
	script("spawn")->call("place", player);
	build_toe_spheres();
	callable_mp(this, &LabGeneralPlayground::start_third_person).call_deferred();
	CanvasLayer *layer = memnew(CanvasLayer);
	add_child(layer);
	_label = memnew(Label);
	_label->set_position(Vector2(16, 12));
	layer->add_child(_label);
	update_label();
}

// Start in third person (this scene is about watching the feet) via the V-key action.
void LabGeneralPlayground::start_third_person() {
	if ((bool)player->get("_debug_cam_active")) { // the player starts in third person now: the key below TOGGLES, it put the lab back into first person
		return;
	}
	for (bool pressed : { true, false }) {
		Ref<InputEventAction> press;
		press.instantiate();
		press->set_action("debug_camera");
		press->set_pressed(pressed);
		Input::get_singleton()->parse_input_event(press);
	}
}

// F6 toggles v2. Not the `debug_camera` action: that is the player's own V camera key.
void LabGeneralPlayground::_unhandled_key_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && !key->is_echo() && key->get_keycode() == KEY_F6 && _label != nullptr) {
		_v2->set("enabled", !(bool)_v2->get("enabled"));
		update_label();
	}
}

void LabGeneralPlayground::update_label() {
	_label->set_text(vformat("Foot IK v2 (flat / ramps 15-45 / stairs 0.10 / 0.20; the 0.35 m one is not walkable): %s   [F6]\nweight=%.2f  ankle_height=%.3f  max_lift=%.3f",
			(bool)_v2->get("enabled") ? "ON" : "OFF", (double)_v2->get("weight"), (double)_v2->get("ankle_height"), (double)_v2->get("max_lift")));
}

// Flat + ramps (lanes 0-3) run left of the spawn; the staircases (4-6) are just right of it.
double LabGeneralPlayground::lane_x(int64_t p_lane) const {
	if (p_lane >= STAIR_FIRST_LANE) {
		return STAIR_LANE_X + (double)(p_lane - STAIR_FIRST_LANE) * STAIR_LANE_SPACING;
	}
	return -(double)p_lane * LANE_SPACING;
}

// Ramps climb toward -Z (the character's default forward), so walking forward ascends them.
void LabGeneralPlayground::build_terrain() {
	for (int index = 0; index < 3; ++index) {
		const double angle = RAMP_ANGLES[index];
		// Wide enough that the cross-slope strafe test stays on the ramp.
		StaticBody3D *ramp = add_box(Vector3(), Vector3(6.0, 0.4, RAMP_RUN));
		ramp->set_name(vformat("Ramp%d", (int64_t)angle));
		if ((int)angle == 45 && has_arg("--ramp45-stair-clips")) {
			// only with this flag the 45 degree ramp counts as a staircase and the player plays the authored stair clips on it
			ramp->set_collision_layer(ramp->get_collision_layer() | (uint32_t)PlayerStairClips::stair_contact_layer());
		}
		ramp->set_rotation(Vector3(Math::deg_to_rad(angle), 0.0, 0.0));
		// Sunk by the lip the 0.4 m thick box would have: the low end's top corner meets the floor, as a real ramp does.
		ramp->set_position(Vector3(lane_x(1 + index), RAMP_RUN * 0.5 * Math::sin(Math::deg_to_rad(angle)) - RAMP_LIP * Math::cos(Math::deg_to_rad(angle)), 0.0));
	}
	for (int index = 0; index < 3; ++index) {
		const double step_height = STAIR_HEIGHTS[index];
		for (int step = 0; step < STAIR_STEPS; ++step) {
			const double top = step_height * (double)(step + 1);
			StaticBody3D *tread = add_box(Vector3(lane_x(4 + index), top * 0.5 - 0.1, RAMP_RUN * 0.5 - TREAD * (double)step), Vector3(3.0, top + 0.2, TREAD));
			tread->set_name(vformat("Stair%03d_step%d", (int64_t)(step_height * 100.0), step + 1));
		}
	}
}

StaticBody3D *LabGeneralPlayground::add_box(const Vector3 &p_position, const Vector3 &p_size) {
	StaticBody3D *made = memnew(StaticBody3D);
	made->set_collision_layer(1);
	CollisionShape3D *shape = memnew(CollisionShape3D);
	Ref<BoxShape3D> box;
	box.instantiate();
	box->set_size(p_size);
	shape->set_shape(box);
	made->add_child(shape);
	MeshInstance3D *mesh = memnew(MeshInstance3D);
	Ref<BoxMesh> box_mesh;
	box_mesh.instantiate();
	box_mesh->set_size(p_size);
	mesh->set_mesh(box_mesh);
	Ref<StandardMaterial3D> paint; // light blue: the ramps and stairs stand out from the floor
	paint.instantiate();
	paint->set_albedo(Color(0.55, 0.78, 1.0));
	mesh->set_material_override(paint);
	made->add_child(mesh);
	add_child(made);
	made->set_position(p_position);
	return made;
}

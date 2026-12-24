// The two looks of the DG locomotion body (see lab_dg_locomotion_native.h).

#include "lab_dg_locomotion_native.h"

#include "lab_check_native.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/animation_node_blend_space1_d.hpp>
#include <godot_cpp/classes/animation_node_blend_space2d.hpp>
#include <godot_cpp/classes/animation_node_state_machine_transition.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/world3d.hpp>

using namespace godot;

namespace {
constexpr double WALK = 3.0, RUN = 3.75, SPRINT = 7.5, CROUCH = 1.35; // m/s: the speed the clips are for
constexpr double DIAGONAL = 0.707;

// of the game's rig
constexpr double TURN_180 = 135.0; // degrees from which the 180 degree clip is used
constexpr double SLOPE_ENTER = 10.0, SLOPE_EXIT = 7.0; // degrees: from here a flat walk is seen to skate (the clips are made for 45), and the lower one so that it does not flicker
constexpr double STEP_DOWN = 0.60, EDGE_DROP = 1.20; // m: a drop under these is a step or an edge, not a fall
constexpr double AIR_GRACE = 0.10; // s off the floor that change nothing: the round capsule loses it for a frame or two on every stair
constexpr double RISE = 0.5; // m/s upwards that make it a jump
constexpr double HARD_LANDING = -6.0; // m/s
constexpr double LAND_HOLD = 0.55, STEP_LAND_HOLD = 0.22; // s a landing clip may hold the body

const struct {
	const char *clip;
	double speed;
} UPHILL[] = { { "walk_uphill", 3.0 }, { "walk_uphill_fast", 4.2 }, { "run_uphill", 5.6 } }, // (the speeds are guessed from the poses: the game's files have none. Only their order matters)
		DOWNHILL[] = { { "walk_downhill", 3.0 }, { "walk_downhill_fast", 4.2 }, { "run_downhill", 5.6 } };

const char *const ONCE[] = { "turn_", "jump_start", "land_", "step_down", "edge_drop", "slide_" }; // how the clips that do not loop begin
} // namespace

// --- what both share ---

bool DGLocomotionVisual::load_model(const String &p_path) {
	model = lab_scene<Node3D>(p_path);
	ERR_FAIL_NULL_V_MSG(model, false, "DG locomotion: could not load " + p_path);
	model->set_rotation(Vector3(0.0, Math_PI, 0.0)); // (both models look along +Z, the body along -Z)
	add_child(model);
	skeleton = Object::cast_to<Skeleton3D>(model->find_child("Skeleton3D", true, false));
	player = Object::cast_to<AnimationPlayer>(model->find_child("AnimationPlayer", true, false));
	ERR_FAIL_COND_V_MSG(skeleton == nullptr || player == nullptr, false, "DG locomotion: the model has no Skeleton3D or AnimationPlayer");
	player->set_root_node(player->get_path_to(model));
	states.instantiate();
	return true;
}

Ref<AnimationNodeAnimation> DGLocomotionVisual::clip_node(const String &p_clip) const {
	Ref<AnimationNodeAnimation> node;
	node.instantiate();
	node->set_animation(p_clip);
	return node;
}

Ref<AnimationRootNode> DGLocomotionVisual::plane(const std::vector<Point> &p_points, double p_reach, const String &p_prefix) const {
	Ref<AnimationNodeBlendSpace2D> space;
	space.instantiate();
	space->set_min_space(Vector2(-p_reach, -p_reach));
	space->set_max_space(Vector2(p_reach, p_reach));
	for (const Point &point : p_points) {
		if (player->has_animation(p_prefix + String(point.clip))) {
			space->add_blend_point(clip_node(p_prefix + String(point.clip)), Vector2(point.x, point.y));
		}
	}
	return space;
}

PackedStringArray DGLocomotionVisual::state_names() const {
	PackedStringArray names;
	const TypedArray<StringName> nodes = states->get_node_list();
	for (int64_t i = 0; i < nodes.size(); i++) {
		names.push_back(nodes[i]);
	}
	return names;
}

void DGLocomotionVisual::start_tree() {
	PackedStringArray names = state_names();
	names.erase("Start");
	names.erase("End");
	for (const String &from : names) {
		for (const String &to : names) {
			if (from != to) {
				Ref<AnimationNodeStateMachineTransition> transition;
				transition.instantiate();
				transition->set_xfade_time(0.15);
				states->add_transition(from, to, transition);
			}
		}
	}
	tree = memnew(AnimationTree);
	add_child(tree);
	tree->set_animation_player(tree->get_path_to(player));
	tree->set_tree_root(states);
	tree->set_active(true);
	playback = tree->get("parameters/playback");
}

void DGLocomotionVisual::travel(const StringName &p_state) {
	if (!has_state(p_state)) {
		return;
	}
	if (turn_state != StringName()) {
		turn_state = StringName();
		player->set_speed_scale(1.0);
	}
	if (playback->get_current_node() != p_state) {
		playback->travel(p_state);
	}
}

Vector2 DGLocomotionVisual::local_velocity() const {
	const Vector3 local = body->get_global_transform().basis.inverse().xform(body->get_velocity());
	return Vector2(local.x, -local.z);
}

// --- the Y Bot ---

void DGYBotVisual::build() {
	if (!load_model("res://assets/models/mixamo_characters/Y Bot.fbx")) {
		return;
	}
	const struct {
		const char *name, *file;
		bool loops;
	} clips[] = { { "idle", "N_Pose", true }, { "walk_f", "N_Walk_F", true }, { "walk_b", "N_Walk_B", true }, { "walk_lf", "N_Walk_LF", true }, { "walk_rf", "N_Walk_RF", true }, { "walk_lb", "N_Walk_LB", true },
		{ "walk_rb", "N_Walk_RB", true }, { "run_f", "N_Run_F", true }, { "run_b", "N_Run_B", true }, { "run_lf", "N_Run_LF", true }, { "run_rf", "N_Run_RF", true }, { "run_lb", "N_Run_LB", true },
		{ "run_rb", "N_Run_RB", true }, { "crouch_idle", "CLF_Pose", true }, { "crouch_f", "CLF_Walk_F", true }, { "crouch_b", "CLF_Walk_B", true }, { "crouch_l", "CLF_Walk_L", true },
		{ "crouch_r", "CLF_Walk_R", true }, { "jump", "N_JumpLoop", true }, { "fall", "N_FallLoop", true }, { "turn_l90", "N_TurnIP_L90", false }, { "turn_r90", "N_TurnIP_R90", false },
		{ "turn_l180", "N_TurnIP_L180", false }, { "turn_r180", "N_TurnIP_R180", false } };
	Ref<AnimationLibrary> library;
	library.instantiate();
	for (const auto &clip : clips) {
		const Ref<Animation> animation = lab_load<Animation>(vformat("res://assets/models/als_retarget_test/ALS_%s_on_ybot.res", clip.file));
		ERR_CONTINUE_MSG(animation.is_null(), vformat("DG locomotion: missing clip %s", clip.file));
		const Ref<Animation> copy = animation->duplicate();
		copy->set_loop_mode(clip.loops ? Animation::LOOP_LINEAR : Animation::LOOP_NONE);
		library->add_animation(clip.name, copy);
	}
	player->add_animation_library("clips", library);

	constexpr double W = WALK * DIAGONAL, R = RUN * DIAGONAL;
	states->add_node("Locomotion", plane({ { "idle", 0, 0 }, { "walk_f", 0, WALK }, { "walk_b", 0, -WALK }, { "walk_lf", -W, W }, { "walk_rf", W, W }, { "walk_lb", -W, -W }, { "walk_rb", W, -W }, { "run_f", 0, RUN },
			{ "run_b", 0, -RUN }, { "run_lf", -R, R }, { "run_rf", R, R }, { "run_lb", -R, -R }, { "run_rb", R, -R } }, 8.0, "clips/"));
	states->add_node("Crouch", plane({ { "crouch_idle", 0, 0 }, { "crouch_f", 0, CROUCH }, { "crouch_b", 0, -CROUCH }, { "crouch_l", -CROUCH, 0 }, { "crouch_r", CROUCH, 0 } }, 2.2, "clips/"));
	const char *single[][2] = { { "Jump", "jump" }, { "Fall", "fall" }, { "TurnL90", "turn_l90" }, { "TurnR90", "turn_r90" }, { "TurnL180", "turn_l180" }, { "TurnR180", "turn_r180" } };
	for (const auto &state : single) {
		states->add_node(state[0], clip_node(String("clips/") + state[1]));
	}
	start_tree();
}

void DGYBotVisual::sync(double p_delta) {
	const DGLocomotionMachine::State state = body->machine.state;
	if (state == DGLocomotionMachine::TURN) {
		sync_turn();
	} else if (state == DGLocomotionMachine::AIR) {
		travel(body->get_velocity().y > 0.5 ? "Jump" : "Fall");
	} else {
		const String space = body->wants_crouch ? "Crouch" : "Locomotion";
		travel(space);
		tree->set(vformat("parameters/%s/blend_position", space), local_velocity());
	}
}

void DGYBotVisual::sync_turn() {
	const double angle = body->machine.turn_angle;
	const String kind = String(angle > 0.0 ? "L" : "R") + (Math::abs(angle) >= 130.0 ? "180" : "90");
	player->set_speed_scale(player->get_animation("clips/turn_" + kind.to_lower())->get_length() / MAX(0.05, body->machine.turn_duration));
	if (turn_state != StringName("Turn" + kind)) {
		turn_state = "Turn" + kind;
		playback->travel(turn_state);
	}
}

// --- the game's own rig ---

void DGPlayerVisual::build() {
	if (!load_model("res://assets/models/dg_game_sample/player_locomotion.glb")) {
		return;
	}
	for (const String &name : player->get_animation_list()) {
		bool loops = true;
		for (const char *start : ONCE) {
			loops = loops && !name.begins_with(start);
		}
		player->get_animation(name)->set_loop_mode(loops ? Animation::LOOP_LINEAR : Animation::LOOP_NONE);
	}
	constexpr double W = WALK * DIAGONAL;
	states->add_node("Locomotion", plane({ { "idle", 0, 0 }, { "walk_F", 0, WALK }, { "walk_B", 0, -WALK }, { "walk_L", -WALK, 0 }, { "walk_R", WALK, 0 }, { "walk_FL", -W, W }, { "walk_FR", W, W }, { "walk_BL", -W, -W },
			{ "run_F", 0, RUN }, { "run_B", 0, -RUN }, { "sprint_F", 0, SPRINT } }, SPRINT));
	states->add_node("Crouch", plane({ { "crouch_walk_F", 0, 1 }, { "crouch_walk_B", 0, -1 }, { "crouch_walk_L", -1, 0 }, { "crouch_walk_R", 1, 0 } }, 1.0));
	const char *single[][2] = { { "TurnL90", "turn_L_90" }, { "TurnR90", "turn_R_90" }, { "TurnL180", "turn_L_180" }, { "TurnR180", "turn_R_180" }, { "Jump", "jump_start" }, { "JumpSprint", "jump_start_sprint" },
		{ "LandSoft", "land_soft" }, { "LandHard", "land_hard" }, { "StepDown", "step_down" }, { "StepDownLand", "step_down_land" }, { "EdgeDrop", "edge_drop" },
		{ "Fall", player->has_animation("fall_loop") ? "fall_loop" : "fall" } }; // (baked as fall_loop; Godot's importer takes the `_loop` for a flag and drops it)
	for (const auto &state : single) {
		if (player->has_animation(state[1])) {
			states->add_node(state[0], clip_node(state[1]));
		}
	}
	const auto line = [this](const char *p_state, const auto &p_clips) { // by the speed
		Ref<AnimationNodeBlendSpace1D> space;
		space.instantiate();
		space->set_min_space(p_clips[0].speed);
		space->set_max_space(p_clips[2].speed);
		for (const auto &one : p_clips) {
			if (player->has_animation(one.clip)) {
				space->add_blend_point(clip_node(one.clip), one.speed);
			}
		}
		if (space->get_blend_point_count() > 0) {
			states->add_node(p_state, space);
		}
	};
	line("SlopeUp", UPHILL);
	line("SlopeDown", DOWNHILL);
	start_tree();
}

void DGPlayerVisual::sync(double p_delta) {
	if (playback.is_null() || sync_air(p_delta)) {
		return;
	}
	if (body->machine.state == DGLocomotionMachine::TURN) {
		sync_turn();
		return;
	}
	if (turning) {
		turning = false;
		model->set_rotation(Vector3(0.0, Math_PI, 0.0));
	}
	const double speed = body->get_velocity().length();
	const auto pace = [speed](double p_clip) { return CLAMP(speed / p_clip, 0.6, 1.6); }; // (the feet stay where they are set)
	if (body->wants_crouch) {
		const Vector2 local = local_velocity();
		travel("Crouch");
		tree->set("parameters/Crouch/blend_position", local.length() < 0.15 ? Vector2(0.0, 1.0) : local.normalized()); // (at rest it has no direction: forward, not the four clips at once)
		player->set_speed_scale(pace(WALK));
	} else if (!sync_slope()) {
		travel("Locomotion");
		tree->set("parameters/Locomotion/blend_position", local_velocity());
		player->set_speed_scale(pace(ring_speed()));
	}
}

double DGPlayerVisual::ring_speed() const {
	const double speed = body->get_velocity().length();
	return speed >= (RUN + SPRINT) * 0.5 ? SPRINT : speed >= WALK * 1.15 ? RUN : WALK;
}

// On a slope, going forward (sideways the flat strafe is better). True when it took the frame.
bool DGPlayerVisual::sync_slope() {
	const double speed = body->get_velocity().length(), slope = body->get_slope();
	const Vector2 local = local_velocity();
	const double limit = slope_side != 0 ? SLOPE_EXIT : SLOPE_ENTER;
	slope_side = speed < 0.20 || local.y < local.length() * 0.5 ? 0 : slope >= limit ? 1 : slope <= -limit ? -1 : 0;
	const String state = slope_side > 0 ? "SlopeUp" : "SlopeDown";
	if (slope_side == 0 || !has_state(state)) {
		slope_side = 0;
		return false;
	}
	travel(state);
	tree->set(vformat("parameters/%s/blend_position", state), CLAMP(speed, 3.0, 5.6));
	player->set_speed_scale(1.0);
	return true;
}

void DGPlayerVisual::sync_turn() {
	const double angle = body->machine.turn_angle;
	const String side = angle > 0.0 ? "L" : "R";
	const String kind = Math::abs(angle) >= TURN_180 && has_state("Turn" + side + String("180")) ? "180" : "90";
	const StringName state = "Turn" + side + kind;
	if (!has_state(state)) {
		return;
	}
	player->set_speed_scale(player->get_animation("turn_" + side + String("_") + kind)->get_length() / MAX(0.05, body->machine.turn_duration));
	if (!turning) {
		turning = true;
		turn_base_yaw = body->facing_yaw;
	}
	model->set_rotation(Vector3(0.0, Math_PI - Math::wrapf(body->facing_yaw - turn_base_yaw, -Math_PI, Math_PI), 0.0));
	if (state != turn_state) {
		turn_state = state;
		playback->travel(state);
	}
}

// True while it is in the air or landing. (The floor tells, not the machine: that one can still say Idle or Move in a jump.)
bool DGPlayerVisual::sync_air(double p_delta) {
	if (air == LAND) {
		land_time_left -= p_delta;
		if (land_time_left > 0.0 && body->is_grounded()) {
			return true;
		}
		air = GROUNDED;
		fall_speed = 0.0;
		player->set_speed_scale(1.0);
	}
	if (!body->is_grounded()) {
		air_time += p_delta;
		if (grounded_once && air_time >= AIR_GRACE) {
			sync_airborne();
		}
		return true;
	}
	grounded_once = true;
	air_time = 0.0;
	if (air == GROUNDED) {
		return false;
	}
	start_land();
	return true;
}

void DGPlayerVisual::sync_airborne() {
	const double rise = body->get_velocity().y;
	player->set_speed_scale(1.0);
	if (air != GROUNDED) {
		fall_speed = MIN(fall_speed, rise);
		if (air == JUMP && rise <= 0.0) {
			air = FALL;
			travel("Fall");
		}
		return;
	}
	fall_speed = rise;
	if (rise > RISE) {
		air = JUMP;
		travel(body->get_velocity().length() >= (RUN + SPRINT) * 0.5 && has_state("JumpSprint") ? "JumpSprint" : "Jump");
		return;
	}
	const double drop = drop_below(EDGE_DROP); // (measured now: the fall has not happened yet)
	air = drop < STEP_DOWN && has_state("StepDown") ? STEP : drop < EDGE_DROP && has_state("EdgeDrop") ? EDGE : FALL;
	travel(air == STEP ? "StepDown" : air == EDGE ? "EdgeDrop" : "Fall");
}

// Metres to the floor under it, or the limit.
double DGPlayerVisual::drop_below(double p_limit) const {
	const Vector3 from = body->get_global_position() + Vector3(0.0, 0.05, 0.0);
	const Dictionary hit = body->get_world_3d()->get_direct_space_state()->intersect_ray(PhysicsRayQueryParameters3D::create(from, from - Vector3(0.0, p_limit, 0.0), 1, { body->get_rid() }));
	return hit.is_empty() ? p_limit : from.y - Vector3(hit["position"]).y;
}

void DGPlayerVisual::start_land() {
	const bool step = air == STEP && has_state("StepDownLand"), hard = fall_speed <= HARD_LANDING && has_state("LandHard");
	const String clip = step ? "step_down_land" : hard ? "land_hard" : "land_soft";
	if (!player->has_animation(clip)) {
		air = GROUNDED;
		fall_speed = 0.0;
		return;
	}
	air = LAND;
	playback->travel(step ? "StepDownLand" : hard ? "LandHard" : "LandSoft");
	land_time_left = MIN((double)player->get_animation(clip)->get_length(), step ? STEP_LAND_HOLD : LAND_HOLD);
	player->set_speed_scale(1.0);
}

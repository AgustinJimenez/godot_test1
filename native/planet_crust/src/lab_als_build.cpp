// The ALS locomotion prototype's scene: its ground, its body, its clips and its animation tree (see lab_als_native.h).

#include "lab_als_native.h"

#include "foot_ik_v2_install_native.h"
#include "humanoid_retargeter_native.h"
#include "rig_map_native.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/animation_node_blend2.hpp>
#include <godot_cpp/classes/animation_node_blend_space1_d.hpp>
#include <godot_cpp/classes/animation_node_blend_space2d.hpp>
#include <godot_cpp/classes/animation_node_blend_tree.hpp>
#include <godot_cpp/classes/animation_node_state_machine.hpp>
#include <godot_cpp/classes/animation_node_state_machine_transition.hpp>
#include <godot_cpp/classes/animation_node_time_scale.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/csg_box3d.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_map.hpp>

using namespace godot;
using namespace als;

namespace {
struct Clip {
	const char *name, *file;
	double right, ahead; // the way it walks
	double speed; // of its place in the blend (0: not in one)
};
const Clip STANDING[] = { // (ALS has no clips straight to the side)
	{ "walk_f", "N_Walk_F", 0, 1, WALK_SPEED }, { "walk_b", "N_Walk_B", 0, -1, WALK_SPEED }, { "walk_lf", "N_Walk_LF", -0.707, 0.707, WALK_SPEED }, { "walk_rf", "N_Walk_RF", 0.707, 0.707, WALK_SPEED },
	{ "walk_lb", "N_Walk_LB", -0.707, -0.707, WALK_SPEED }, { "walk_rb", "N_Walk_RB", 0.707, -0.707, WALK_SPEED }, { "run_f", "N_Run_F", 0, 1, RUN_SPEED }, { "run_b", "N_Run_B", 0, -1, RUN_SPEED },
	{ "run_lf", "N_Run_LF", -0.707, 0.707, RUN_SPEED }, { "run_rf", "N_Run_RF", 0.707, 0.707, RUN_SPEED }, { "run_lb", "N_Run_LB", -0.707, -0.707, RUN_SPEED }, { "run_rb", "N_Run_RB", 0.707, -0.707, RUN_SPEED }
};
const Clip CROUCHED[] = { { "crouch_f", "CLF_Walk_F", 0, 1, 2.0 }, { "crouch_b", "CLF_Walk_B", 0, -1, 2.0 }, { "crouch_l", "CLF_Walk_L", -1, 0, 2.0 }, { "crouch_r", "CLF_Walk_R", 1, 0, 2.0 } };
const Clip LOOPED[] = { { "idle", "N_Pose" }, { "jump", "N_JumpLoop" }, { "fall", "N_FallLoop" }, { "crouch_idle", "CLF_Pose" }, { "sprint", "N_Sprint_F" } }; // (the sprint goes forwards only, as ALS's movement direction does)
const Clip ONCE[] = { { "mantle_low", "N_Mantle_1m_RH" }, { "mantle_high", "N_Mantle_2m" }, { "land_light", "N_Land_Light" }, { "land_heavy", "N_Land_Heavy" }, { "turn_l90", "N_TurnIP_L90" }, { "turn_r90", "N_TurnIP_R90" },
	{ "turn_l180", "N_TurnIP_L180" }, { "turn_r180", "N_TurnIP_R180" } };

Ref<AnimationNodeAnimation> clip_node(const char *p_clip) {
	Ref<AnimationNodeAnimation> node;
	node.instantiate();
	node->set_animation(String("clips/") + p_clip);
	return node;
}

// The idle in the middle and the clips round it, each where its own speed and way are.
template <int N>
Ref<AnimationNodeBlendSpace2D> ring(const char *p_idle, const Clip (&p_clips)[N], double p_reach) {
	Ref<AnimationNodeBlendSpace2D> space;
	space.instantiate();
	space->set_min_space(Vector2(-p_reach, -p_reach));
	space->set_max_space(Vector2(p_reach, p_reach));
	space->add_blend_point(clip_node(p_idle), Vector2());
	for (const Clip &clip : p_clips) {
		space->add_blend_point(clip_node(clip.name), Vector2(clip.right, clip.ahead) * clip.speed);
	}
	return space;
}

// A node played at a rate that can be set (Godot has none for a state).
Ref<AnimationNodeBlendTree> timed(const Ref<AnimationNode> &p_node, const StringName &p_name, const StringName &p_scale) {
	Ref<AnimationNodeBlendTree> tree;
	tree.instantiate();
	tree->add_node(p_name, p_node);
	Ref<AnimationNodeTimeScale> scale;
	scale.instantiate();
	tree->add_node(p_scale, scale);
	tree->connect_node(p_scale, 0, p_name);
	tree->connect_node("output", 0, p_scale);
	return tree;
}

Ref<Curve> curve(std::initializer_list<Vector2> p_points, double p_end = 1.0) {
	Ref<Curve> out;
	out.instantiate();
	out->set_max_domain(p_end);
	for (const Vector2 &point : p_points) {
		out->add_point(point);
	}
	return out;
}
} // namespace

void AlsLocomotionPrototype::_ready() {
	make_curves();
	add_actions();
	build_terrain();
	build_player();
	CanvasLayer *layer = memnew(CanvasLayer);
	add_child(layer);
	mode_label = memnew(Label);
	mode_label->set_position(Vector2(16.0, 16.0));
	layer->add_child(mode_label);
	show_mode();
	Input::get_singleton()->set_mouse_mode(Input::MOUSE_MODE_CAPTURED);
}

// ALS's own curves, key by key. (A Curve cuts off whatever lies outside its domain and its values, without a word: they are widened first.)
void AlsLocomotionPrototype::make_curves() {
	lean_curve.instantiate(); // LeanInAirAmount by the vertical speed
	lean_curve->set_min_domain(-40.0);
	lean_curve->set_max_domain(0.0);
	lean_curve->set_min_value(-1.0);
	lean_curve->add_point(Vector2(-40.0, 0.0));
	lean_curve->add_point(Vector2(-32.77683, -0.122851), -0.0533, -0.0533);
	lean_curve->add_point(Vector2(-22.51931, -0.932240), -0.0466, -0.0466);
	lean_curve->add_point(Vector2(-12.47549, -0.794192), 0.0858, 0.0858);
	lean_curve->add_point(Vector2(0.0, 1.0));
	land_curve.instantiate(); // LandPredictionBlend by how far down the trace the ground is
	land_curve->add_point(Vector2(0.0, 1.0), 0.0, -2.066087);
	land_curve->add_point(Vector2(1.0, 0.0), -2.066088, 0.0);
	mantle_low = { curve({ Vector2(0.0, 0.0), Vector2(0.3, 0.0), Vector2(0.7, 1.0), Vector2(1.0, 1.0) }), curve({ Vector2(0.1, 0.0), Vector2(0.4, 1.0) }), curve({ Vector2(0.3, 0.0), Vector2(0.6, 1.0) }), 1.0 };
	mantle_high = { curve({ Vector2(0.0, 0.0), Vector2(0.333, 0.0), Vector2(1.0, 1.0), Vector2(2.1, 1.0) }, 2.1), curve({ Vector2(0.0, 0.0), Vector2(0.3, 1.0) }, 2.1),
		curve({ Vector2(0.0, 0.0), Vector2(0.333, 0.0), Vector2(0.7, 1.0) }, 2.1), 2.1 };
}

// The game's input map has no walk key: added for this run only.
void AlsLocomotionPrototype::add_actions() {
	InputMap *map = InputMap::get_singleton();
	const std::pair<const char *, Key> actions[] = { { "als_prototype_walk", KEY_ALT }, { "als_prototype_crouch", KEY_CTRL } };
	for (const auto &action : actions) {
		if (!map->has_action(action.first)) {
			Ref<InputEventKey> key;
			key.instantiate();
			key->set_physical_keycode(action.second);
			map->add_action(action.first);
			map->action_add_event(action.first, key);
		}
	}
}

// A floor, ramps of 15, 30 and 45 degrees, two flights of stairs (0.15 and 0.3 m) and two ledges (1 and 1.8 m).
void AlsLocomotionPrototype::build_terrain() {
	const auto box = [this](const Vector3 &p_size, const Vector3 &p_at) {
		CSGBox3D *out = memnew(CSGBox3D);
		out->set_size(p_size);
		out->set_position(p_at);
		out->set_use_collision(true);
		add_child(out);
		return out;
	};
	box(Vector3(40.0, 0.2, 40.0), Vector3(0.0, -0.1, 0.0));
	for (int i = 0; i < 3; i++) {
		const Basis lean(Vector3(1, 0, 0), -Math::deg_to_rad(15.0 + 15.0 * i));
		box(Vector3(3.0, 0.3, 4.0), Vector3())->set_transform(Transform3D(lean, Vector3(-12.0 + i * 6.0, 0.0, -6.0) + lean.xform(Vector3(0.0, -0.15, 2.0))));
	}
	for (const double x : { 6.0, 12.0 }) {
		for (int i = 0; i < 8; i++) { // (the treads are deeper than the capsule is wide, or it would always touch the next riser and never go up)
			const double top = (x < 10.0 ? 0.15 : 0.3) * (i + 1);
			box(Vector3(2.0, top, 0.9), Vector3(x, top * 0.5, -6.0 - 0.9 * i));
		}
	}
	box(Vector3(3.0, 1.0, 2.0), Vector3(0.0, 0.5, 4.0));
	box(Vector3(3.0, 1.8, 2.0), Vector3(4.0, 0.9, 4.0));
}

void AlsLocomotionPrototype::build_player() {
	body = memnew(CharacterBody3D);
	body->set_position(Vector3(0.0, 1.0, 8.0));
	body->set_floor_snap_length(0.4); // (over a step's height, or every step up is a frame off the floor)
	capsule.instantiate();
	capsule->set_radius(CAPSULE_RADIUS);
	capsule->set_height(CAPSULE_HEIGHT);
	collision = memnew(CollisionShape3D);
	collision->set_shape(capsule);
	collision->set_position(Vector3(0.0, CAPSULE_HEIGHT * 0.5, 0.0));
	body->add_child(collision);

	facing = memnew(AlsBodyFacade);
	body->add_child(facing);
	Node3D *model = lab_scene<Node3D>("res://assets/models/mixamo_characters/Y Bot.fbx");
	model->set_rotation(Vector3(0.0, Math_PI, 0.0)); // (it looks along +Z; turned here, so that the rest can count on -Z)
	facing->add_child(model);
	skeleton = Object::cast_to<Skeleton3D>(model->find_child("Skeleton3D", true, false));
	player = Object::cast_to<AnimationPlayer>(model->find_child("AnimationPlayer", true, false));
	if (player == nullptr) {
		player = memnew(AnimationPlayer);
		facing->add_child(player);
	}
	player->set_root_node(player->get_path_to(skeleton->get_parent()));
	facing->character = model;
	facing->anim_player = player;
	const Variant prefix = HumanoidRetargeter::detect_bone_prefix(skeleton);
	facing->_target_humanoid_map = prefix.get_type() == Variant::NIL || String(prefix) == "B-" ? HumanoidRigMap::auto_map(skeleton) : HumanoidRigMap::full_map_from_prefix(skeleton, prefix);
	build_clips();
	build_tree();

	pivot = memnew(Node3D);
	pivot->set_position(Vector3(0.0, 1.6, 0.0));
	body->add_child(pivot);
	camera = memnew(Camera3D);
	camera->set_fov(90.0); // ALS_CharacterBP's ThirdPersonFOV
	add_child(camera); // (not under the body: it lags behind it in the world)
	camera->make_current();
	add_child(body);

	// The order counts, each works on the pose the one before left; and the body has to be in the tree, the foot IK adds children as it starts.
	foot_ik = FootIKV2InstallNative::install(facing, skeleton);
	spine_twist = memnew(AlsSpineTwist);
	spine_twist->body = facing;
	skeleton->add_child(spine_twist);
	mantle_hands = memnew(AlsMantleHands);
	mantle_hands->body = facing;
	skeleton->add_child(mantle_hands);
}

void AlsLocomotionPrototype::build_clips() {
	Ref<AnimationLibrary> library;
	library.instantiate();
	const String to = player->get_node<Node>(player->get_root_node())->get_path_to(skeleton);
	const auto add = [&](const Clip &p_clip, Animation::LoopMode p_loop) {
		const Ref<Animation> source = lab_load<Animation>(vformat("res://assets/models/als_retarget_test/ALS_%s_on_ybot.res", p_clip.file));
		ERR_FAIL_COND_MSG(source.is_null(), vformat("ALS prototype: missing clip %s", p_clip.file));
		const Ref<Animation> clip = source->duplicate();
		clip->set_loop_mode(p_loop);
		for (int track = 0; track < clip->get_track_count(); track++) { // (they were made with the skeleton at another path)
			const NodePath path = clip->track_get_path(track);
			if (path.get_subname_count() > 0) {
				clip->track_set_path(track, NodePath(to + String(":") + String(path.get_subname(0))));
			}
		}
		library->add_animation(p_clip.name, clip);
	};
	for (const Clip &clip : LOOPED) {
		add(clip, Animation::LOOP_LINEAR);
	}
	for (const Clip &clip : STANDING) {
		add(clip, Animation::LOOP_LINEAR);
	}
	for (const Clip &clip : CROUCHED) {
		add(clip, Animation::LOOP_LINEAR);
	}
	for (const Clip &clip : ONCE) {
		add(clip, Animation::LOOP_NONE);
	}
	player->add_animation_library("clips", library);
}

// Grounded (standing, sprinting and crouched, blended, at the pace of the feet), Airborne, Landing, two mantles and four turns. Every change of state is asked for, none comes by itself.
void AlsLocomotionPrototype::build_tree() {
	Ref<AnimationNodeStateMachine> states;
	states.instantiate();
	const auto link = [&](const StringName &p_from, const StringName &p_to, double p_fade) {
		Ref<AnimationNodeStateMachineTransition> transition;
		transition.instantiate();
		transition->set_xfade_time(p_fade);
		transition->set_advance_mode(AnimationNodeStateMachineTransition::ADVANCE_MODE_DISABLED);
		states->add_transition(p_from, p_to, transition);
	};

	Ref<AnimationNodeBlendTree> ground;
	ground.instantiate();
	ground->add_node("StandBlend", ring("idle", STANDING, SPRINT_SPEED));
	ground->add_node("CrouchBlend", ring("crouch_idle", CROUCHED, 3.0));
	ground->add_node("SprintClip", clip_node("sprint"));
	for (const char *name : { "StanceBlend", "SprintBlend" }) {
		Ref<AnimationNodeBlend2> blend;
		blend.instantiate();
		blend->set_use_sync(true); // (the run takes 0.8 s and the sprint 0.6: not in step, one arm would be forward and the other back at once)
		ground->add_node(name, blend);
	}
	Ref<AnimationNodeTimeScale> pace;
	pace.instantiate();
	ground->add_node("GroundTimeScale", pace);
	ground->connect_node("SprintBlend", 0, "StandBlend");
	ground->connect_node("SprintBlend", 1, "SprintClip");
	ground->connect_node("StanceBlend", 0, "SprintBlend");
	ground->connect_node("StanceBlend", 1, "CrouchBlend");
	ground->connect_node("GroundTimeScale", 0, "StanceBlend");
	ground->connect_node("output", 0, "GroundTimeScale");
	states->add_node("Grounded", ground);

	Ref<AnimationNodeBlendSpace1D> air; // by the vertical speed
	air.instantiate();
	air->set_min_space(-AIR_BLEND_SPEED);
	air->set_max_space(AIR_BLEND_SPEED);
	air->add_blend_point(clip_node("fall"), -AIR_BLEND_SPEED);
	air->add_blend_point(clip_node("jump"), AIR_BLEND_SPEED);
	states->add_node("Airborne", timed(air, "AirBlend", "JumpTimeScale"));
	link("Grounded", "Airborne", 0.15);
	link("Airborne", "Grounded", 0.2);

	land_node = clip_node("land_light"); // (the clip is chosen at each landing)
	states->add_node("Landing", land_node);
	link("Airborne", "Landing", 0.1);
	link("Landing", "Grounded", 0.2);

	const char *mantles[][2] = { { "MantleLow", "mantle_low" }, { "MantleHigh", "mantle_high" } };
	for (const auto &mantle : mantles) {
		states->add_node(mantle[0], timed(clip_node(mantle[1]), "Clip", "PlayRate"));
		link("Grounded", mantle[0], 0.1);
		link("Airborne", mantle[0], 0.1);
		link(mantle[0], "Grounded", 0.15);
	}
	const char *turns[][2] = { { "TurnL90", "turn_l90" }, { "TurnR90", "turn_r90" }, { "TurnL180", "turn_l180" }, { "TurnR180", "turn_r180" } };
	for (const auto &turn : turns) {
		states->add_node(turn[0], clip_node(turn[1]));
		link("Grounded", turn[0], 0.15);
		link(turn[0], "Grounded", 0.15);
	}

	tree = memnew(AnimationTree);
	tree->set_tree_root(states);
	facing->add_child(tree);
	tree->set_animation_player(tree->get_path_to(player));
	tree->set_active(true);
}

void AlsLocomotionPrototype::show_mode() {
	mode_label->set_text(vformat("Rotation mode: %s  |  %s  (G toggles mode, Ctrl crouch, Alt walk, Shift sprint)", rotation_mode == VELOCITY_DIRECTION ? "Velocity Direction" : "Looking Direction",
			crouching ? "Crouching" : "Standing"));
}

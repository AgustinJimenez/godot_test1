#include "climb_faces_native.h"
#include "climb_clips_native.h"

#include "player_climb_native.h"

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

// ---------------------------------------------------------------- feet and hands

ClimbFootSteps::ClimbFootSteps() {
	Ref<RandomNumberGenerator> r;
	r.instantiate();
	set_rng(r); // (replaced by the shuffle's, so a seed repeats the legs too)
}

void ClimbFootSteps::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_native"), &ClimbFootSteps::get_native);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "native", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_native");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "rng", PROPERTY_HINT_RESOURCE_TYPE, "RandomNumberGenerator", PROPERTY_USAGE_NONE), "set_rng", "get_rng");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "stance"), "set_stance", "get_stance");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "steps"), "set_steps", "get_steps");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "step_lengths"), "set_step_lengths", "get_step_lengths");
}

ClimbHandShuffle::ClimbHandShuffle() {
	Ref<RandomNumberGenerator> r;
	r.instantiate();
	r->randomize();
	set_rng(r);
}

void ClimbHandShuffle::set_seed(int64_t p_seed) {
	Ref<RandomNumberGenerator> r = get_rng();
	if (r.is_valid()) {
		r->set_seed(p_seed);
	}
}

void ClimbHandShuffle::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_native"), &ClimbHandShuffle::get_native);
	ClassDB::bind_method(D_METHOD("set_seed", "seed_value"), &ClimbHandShuffle::set_seed);
	ClassDB::bind_static_method("ClimbHandShuffle", D_METHOD("home_const"), &ClimbHandShuffle::home_const);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "native", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_native");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "rng", PROPERTY_HINT_RESOURCE_TYPE, "RandomNumberGenerator", PROPERTY_USAGE_NONE), "set_rng", "get_rng");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "home"), "set_home", "get_home");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "hops"), "set_hops", "get_hops");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "cycles"), "set_cycles", "get_cycles");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "effort"), "set_effort", "get_effort");
	ClassDB::bind_integer_constant(get_class_static(), "", "READY", 0);
	ClassDB::bind_integer_constant(get_class_static(), "", "REACH", 1);
	ClassDB::bind_integer_constant(get_class_static(), "", "SHIFT", 2);
	ClassDB::bind_integer_constant(get_class_static(), "", "CATCH", 3);
}

// ---------------------------------------------------------------- wall of holds

ClimbWall::ClimbWall() {
	native.instantiate();
}

Vector3 ClimbWall::get_normal() const {
	return native.is_valid() ? native->get_normal() : Vector3(0, 0, 1);
}

Ref<ClimbWall> ClimbWall::setup(Object *p_climb, Object *p_player) {
	climb_id = p_climb ? p_climb->get_instance_id() : ObjectID();
	player_id = p_player ? p_player->get_instance_id() : ObjectID();
	native->setup(PlayerClimb::shoulder_back(), PlayerClimb::knee_side(), PlayerClimb::knee_into());
	return Ref<ClimbWall>(this);
}

bool ClimbWall::begin() {
	Node3D *player = Object::cast_to<Node3D>(ObjectDB::get_instance(player_id));
	if (!player || !player->is_inside_tree()) {
		return false;
	}
	return native->begin(player->get_global_position(), player->get_tree()->get_nodes_in_group("climb_hold")); // (the holds in the tree are read now: they may come and go)
}

bool ClimbWall::update(double p_delta, const Vector2 &p_input) {
	Node3D *player = Object::cast_to<Node3D>(ObjectDB::get_instance(player_id));
	PlayerClimb *climb = Object::cast_to<PlayerClimb>(ObjectDB::get_instance(climb_id));
	if (!player || !climb) {
		return false;
	}
	Dictionary step = native->update(p_delta, p_input, player->get_global_position(), climb->hang_drop());
	if (bool(step.get("done", false))) {
		return false; // (the holds the hands were on are gone)
	}
	player->set_global_position(step["position"]);
	climb->face(-get_normal(), p_delta);
	Object *hands = climb->get_hands();
	if (!hands) {
		return true;
	}
	hands->set("targets", step["hands"]);
	hands->set("weight", 1.0);
	Dictionary ft = hands->get("foot_targets");
	ft.clear();
	ft.merge(step["feet"], true);
	hands->set("knee_way", step["knee_way"]);
	Dictionary kw = hands->get("knee_ways");
	kw.merge(step["knee_ways"], true);
	hands->set("foot_weight", step["foot_weight"]);
	return true;
}

bool ClimbWall::at_top(const Vector2 &p_input) {
	Node3D *player = Object::cast_to<Node3D>(ObjectDB::get_instance(player_id));
	PlayerClimb *climb = Object::cast_to<PlayerClimb>(ObjectDB::get_instance(climb_id));
	return player && climb && native->at_top(p_input, player->get_global_position(), climb->hang_drop());
}

bool ClimbWall::pick_blocked(const Vector2 &p_input) {
	Node3D *player = Object::cast_to<Node3D>(ObjectDB::get_instance(player_id));
	PlayerClimb *climb = Object::cast_to<PlayerClimb>(ObjectDB::get_instance(climb_id));
	return player && climb && native->pick_blocked(p_input, player->get_global_position(), climb->hang_drop());
}

void ClimbWall::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_native"), &ClimbWall::get_native);
	ClassDB::bind_method(D_METHOD("get_normal"), &ClimbWall::get_normal);
	ClassDB::bind_method(D_METHOD("setup", "climb", "player"), &ClimbWall::setup);
	ClassDB::bind_method(D_METHOD("begin"), &ClimbWall::begin);
	ClassDB::bind_method(D_METHOD("update", "delta", "input"), &ClimbWall::update);
	ClassDB::bind_method(D_METHOD("at_top", "input"), &ClimbWall::at_top);
	ClassDB::bind_method(D_METHOD("pick_blocked", "input"), &ClimbWall::pick_blocked);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "native", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_native");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "normal", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_normal");
}

// ---------------------------------------------------------------- zipline and bars

void ClimbZipline::_ready() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	add_to_group(group);
	const double length = end.length();
	MeshInstance3D *mesh = memnew(MeshInstance3D);
	Ref<CylinderMesh> cylinder;
	cylinder.instantiate();
	cylinder->set_top_radius(thickness);
	cylinder->set_bottom_radius(thickness);
	cylinder->set_height(length);
	mesh->set_mesh(cylinder);
	add_child(mesh);
	mesh->set_position(end * 0.5);
	mesh->set_basis(Basis(Quaternion(Vector3(0, 1, 0), end.normalized())));
}

Vector3 ClimbZipline::start_point() const {
	return get_global_position();
}

Vector3 ClimbZipline::end_point() const {
	return get_global_transform().xform(end);
}

void ClimbZipline::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_end"), &ClimbZipline::get_end);
	ClassDB::bind_method(D_METHOD("set_end", "end"), &ClimbZipline::set_end);
	ClassDB::bind_method(D_METHOD("get_thickness"), &ClimbZipline::get_thickness);
	ClassDB::bind_method(D_METHOD("set_thickness", "thickness"), &ClimbZipline::set_thickness);
	ClassDB::bind_method(D_METHOD("get_group"), &ClimbZipline::get_group);
	ClassDB::bind_method(D_METHOD("set_group", "group"), &ClimbZipline::set_group);
	ClassDB::bind_method(D_METHOD("start_point"), &ClimbZipline::start_point);
	ClassDB::bind_method(D_METHOD("end_point"), &ClimbZipline::end_point);
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "end"), "set_end", "get_end");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "thickness"), "set_thickness", "get_thickness");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "group", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_group", "get_group");
}

ClimbMonkeyBars::ClimbMonkeyBars() {
	set_group("monkey_bars");
	set_end(Vector3(6.0, 0.0, 0.0));
	set_thickness(0.03);
}

// ---------------------------------------------------------------- F8 toggle and install

void ClimbToggle::_unhandled_key_input(const Ref<InputEvent> &p_event) {
	Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || key->is_echo() || key->get_keycode() != KEY_F8) {
		return;
	}
	Node *player = get_parent();
	if (!player || player->get("skeleton").operator Object *() == nullptr) { // (not a Player)
		return;
	}
	Variant current = player->get("climb");
	if (current.get_type() == Variant::NIL || current.operator Object *() == nullptr) {
		PlayerClimbInstall::install(player);
	} else {
		PlayerClimbInstall::remove(player);
	}
	const bool on = player->get("climb").operator Object *() != nullptr;
	UtilityFunctions::print(String("Climbing ") + (on ? "ON" : "OFF") + " (F8)");
}

void PlayerClimbInstall::_bind_methods() {
	ClassDB::bind_static_method("PlayerClimbInstall", D_METHOD("install", "player"), &PlayerClimbInstall::install);
	ClassDB::bind_static_method("PlayerClimbInstall", D_METHOD("remove", "player"), &PlayerClimbInstall::remove);
}

Ref<RefCounted> PlayerClimbInstall::install(Object *p_player) {
	Node *player = Object::cast_to<Node>(p_player);
	Object *body = p_player->get("body");
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>((Object *)p_player->get("skeleton"));
	ResourceLoader *loader = ResourceLoader::get_singleton();
	Object *modifier = ClassDB::instantiate("PlayerHandHoldIKModifier");
	Node *modifier_node = Object::cast_to<Node>(modifier);
	modifier_node->set_name("HandHoldIK");
	modifier->set("player_body", body);
	skeleton->add_child(modifier_node); // (after the animation and the leg IK, before nothing else)
	Object *ledge_hands = ClassDB::instantiate("PlayerLedgeHandModifier"); // (after the hand IK: the palms down on the ledge's top, the fingers lying on it)
	Node *ledge_node = Object::cast_to<Node>(ledge_hands);
	ledge_node->set_name("LedgeHands");
	ledge_hands->set("hold", modifier);
	ledge_hands->set("player_body", body);
	skeleton->add_child(ledge_node);
	Ref<PlayerClimb> climb;
	climb.instantiate();
	climb->setup(p_player, modifier);
	climb->set_ledge_hands(ledge_hands);
	p_player->set("climb", climb);
	Object *anim_player = body->get("anim_player");
	Ref<AnimationLibrary> library = anim_player->call("get_animation_library", StringName("moves"));
	Ref<Animation> idle = library->get_animation("unarmed_idle");
	const int track = ClimbClips::hips_track(idle);
	if (track >= 0 && ClimbClips::add_to(library, skeleton, body->get("_target_humanoid_map"), idle->track_get_key_value(track, 0), Object::cast_to<Node3D>(p_player))) {
		climb->use_clips();
	}
	(void)player;
	return climb;
}

void PlayerClimbInstall::remove(Object *p_player) {
	Variant current = p_player->get("climb");
	if (Object *c = current.operator Object *()) {
		c->call("release");
	}
	p_player->set("climb", Variant());
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>((Object *)p_player->get("skeleton"));
	if (!skeleton) {
		return;
	}
	if (Node *ledge = skeleton->get_node_or_null("LedgeHands")) {
		skeleton->remove_child(ledge);
		ledge->queue_free();
	}
	if (Node *modifier = skeleton->get_node_or_null("HandHoldIK")) {
		skeleton->remove_child(modifier);
		modifier->queue_free();
	}
}

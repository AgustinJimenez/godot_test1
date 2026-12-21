#include "player_balance_native.h"

#include "climb_balance_native.h"
#include "climb_motion_native.h"

#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/typed_array.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {
double move_toward_d(double p_from, double p_to, double p_delta) {
	return std::abs(p_to - p_from) <= p_delta ? p_to : p_from + (p_to > p_from ? 1.0 : -1.0) * p_delta;
}
} // namespace

#define PB_PROP(VT, N) \
	ClassDB::bind_method(D_METHOD("get_" #N), &PlayerBalance::get_##N); \
	ClassDB::bind_method(D_METHOD("set_" #N, "value"), &PlayerBalance::set_##N); \
	ADD_PROPERTY(PropertyInfo(VT, #N, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), "set_" #N, "get_" #N);

void PlayerBalance::_bind_methods() {
	ClassDB::bind_method(D_METHOD("setup", "player", "hands"), &PlayerBalance::setup);
	ClassDB::bind_method(D_METHOD("reset"), &PlayerBalance::reset);
	ClassDB::bind_method(D_METHOD("update", "delta"), &PlayerBalance::update);
	ClassDB::bind_static_method("PlayerBalance", D_METHOD("turn_rate"), &PlayerBalance::turn_rate);
	PB_PROP(Variant::BOOL, balancing)
	PB_PROP(Variant::BOOL, turn_enabled)
	PB_PROP(Variant::BOOL, turning)
	PB_PROP(Variant::INT, turns_made)
	PB_PROP(Variant::BOOL, edge_catch_enabled)
	PB_PROP(Variant::FLOAT, wobble)
	PB_PROP(Variant::INT, wobbles_made)
	PB_PROP(Variant::FLOAT, wobble_peak)
	PB_PROP(Variant::FLOAT, arm_weight)
}

Ref<PlayerBalance> PlayerBalance::setup(Object *p_player, Object *p_hands) {
	player_ = p_player;
	hands_ = p_hands;
	walk_speed_ = player_ != nullptr ? (double)player_->get("walk_speed") : 0.0;
	sprint_speed_ = player_ != nullptr ? (double)player_->get("sprint_speed") : 0.0;
	return Ref<PlayerBalance>(this);
}

// Everything it did to the body undone: the walk speeds back, no pivot, no flail, the arms down (another state has the body, or the climb is switched off).
void PlayerBalance::reset() {
	balancing = false;
	turning = false;
	wobble = 0.0;
	arm_weight = 0.0;
	push_held_ = 0.0;
	committed_ = false;
	narrow_time_ = 0.0;
	wide_time_ = 0.0;
	if (player_ != nullptr) {
		player_->set("walk_speed", walk_speed_);
		player_->set("sprint_speed", sprint_speed_);
	}
}

void PlayerBalance::update(double p_delta) {
	CharacterBody3D *body = Object::cast_to<CharacterBody3D>(player_);
	if (body == nullptr) {
		return;
	}
	const bool narrow = body->is_on_floor() && is_narrow();
	narrow_time_ = narrow ? narrow_time_ + p_delta : 0.0;
	wide_time_ = narrow ? 0.0 : wide_time_ + p_delta;
	if (!balancing && narrow_time_ >= HOLD_TIME) {
		balancing = true;
	} else if (balancing && wide_time_ >= HOLD_TIME) {
		balancing = false;
	}
	double pace = balancing && turn_enabled ? turn(p_delta) : 1.0;
	if (edge_catch_enabled && balancing && push_held_ > 0.0 && !committed_) {
		pace *= 1.0 - 0.92 * wobble; // (the body fights the push: it hardly moves toward the void; a held push commits and lets go)
	}
	const double walk = balancing ? std::min(walk_speed_, SLOW_SPEED) * pace : walk_speed_;
	body->set("walk_speed", walk);
	body->set("sprint_speed", balancing ? walk : sprint_speed_);
	arm_weight = move_toward_d(arm_weight, balancing ? 1.0 : 0.0, ARM_RATE * p_delta);
	const bool pushing = edge_catch_enabled && balancing && pushing_off();
	push_held_ = pushing ? push_held_ + p_delta : 0.0;
	committed_ = pushing && (committed_ || push_held_ >= COMMIT_TIME);
	if (pushing && wobble <= 0.01) {
		wobbles_made += 1;
	}
	wobble = move_toward_d(wobble, pushing ? 1.0 : 0.0, (pushing ? WOBBLE_RISE : WOBBLE_FALL) * p_delta);
	wobble_peak = std::max(wobble_peak, wobble);
	wobble_time_ += p_delta;
	place_arms();
}

// The body faces the way it goes: the direction the keys ask (relative to the camera), the turn left to it taken at TURN_RATE with the camera staying where it is; the
// walk keeps only the share the turn left allows, so a reversal on the beam is a slow pivot on the spot and then a walk. Returns the share of the walk speed (1 when
// nothing is asked).
double PlayerBalance::turn(double p_delta) {
	CharacterBody3D *body = Object::cast_to<CharacterBody3D>(player_);
	const Vector2 input = player_->get("debug_movement_input");
	const bool was = turning;
	turning = false;
	if (input.length() < 0.3f) {
		return 1.0;
	}
	const Basis look = player_->call("look_basis");
	const Vector3 wish = look.xform(Vector3(input.x, 0.0f, input.y));
	const Vector3 face = -body->get_global_basis().get_column(2);
	const double angle = Vector2(face.x, face.z).angle_to(Vector2(wish.x, wish.z));
	const Vector2 result = ClimbMotionNative::beam_turn(-angle, TURN_RATE, TURN_WALK_FROM, TURN_WALK_TO, p_delta);
	player_->call("turn_body", (double)result.x);
	turning = std::abs(angle) > TURN_WALK_TO;
	if (turning && !was) {
		turns_made += 1;
	}
	return result.y;
}

// The keys push toward a side of the body where there is no ground just beside the feet (the beam's edge), along the axis that reads as narrow.
bool PlayerBalance::pushing_off() const {
	CharacterBody3D *body = Object::cast_to<CharacterBody3D>(player_);
	const Vector2 input = player_->get("debug_movement_input");
	if (input.length() < 0.3f) {
		return false;
	}
	const Basis look = player_->call("look_basis");
	const Vector3 wish = look.xform(Vector3(input.x, 0.0f, input.y));
	TypedArray<RID> exclude;
	exclude.push_back(body->get_rid());
	const Basis basis = body->get_global_basis();
	return ClimbBalanceNative::pushing_off(body->get_world_3d(), body->get_global_position(), basis.get_column(0), basis.get_column(2), wish, SIDE_PROBE, VOID_DEPTH, EDGE_PROBE, body->get_collision_mask(), exclude);
}

// Ground under the feet but none a little to either side (the void is deeper than VOID_DEPTH), across either of the body's two axes: a body pivoting on a beam has the
// beam along its right axis or its front for a moment, and it is still on a beam.
bool PlayerBalance::is_narrow() const {
	CharacterBody3D *body = Object::cast_to<CharacterBody3D>(player_);
	TypedArray<RID> exclude;
	exclude.push_back(body->get_rid());
	const Basis basis = body->get_global_basis();
	return ClimbBalanceNative::is_narrow(body->get_world_3d(), body->get_global_position(), basis.get_column(0), basis.get_column(2), SIDE_PROBE, VOID_DEPTH, body->get_collision_mask(), exclude);
}

void PlayerBalance::place_arms() {
	if (hands_ == nullptr) {
		return;
	}
	if (arm_weight <= 0.0) {
		Dictionary targets = hands_->get("targets");
		if ((double)hands_->get("weight") > 0.0 && targets.has(StringName("_balance"))) {
			hands_->set("weight", 0.0);
			targets.clear();
		}
		return;
	}
	CharacterBody3D *body = Object::cast_to<CharacterBody3D>(player_);
	const Basis basis = body->get_global_basis();
	const Dictionary wrists = ClimbBalanceNative::arms(body->get_global_position(), basis.get_column(0), -basis.get_column(2), ARM_SPREAD, ARM_HEIGHT, 0.1, wobble, wobble_time_ * WOBBLE_RATE);
	Dictionary targets;
	targets[StringName("left")] = wrists["left"];
	targets[StringName("right")] = wrists["right"];
	targets[StringName("_balance")] = body->get_global_position();
	hands_->set("targets", targets);
	hands_->set("weight", arm_weight);
}

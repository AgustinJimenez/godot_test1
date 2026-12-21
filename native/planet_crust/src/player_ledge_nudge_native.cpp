#include "player_ledge_nudge_native.h"

#include "foot_ik_ledge_native.h"
#include "foot_ik_modifier_native.h"

#include <godot_cpp/classes/character_body3d.hpp>
#include <godot_cpp/classes/kinematic_collision3d.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/core/class_db.hpp>

using namespace godot;

namespace {
// The v2 modifier on the player's skeleton, or null.
FootIKV2Modifier *v2_of(Object *p_player) {
	if (p_player == nullptr) {
		return nullptr;
	}
	Object *body = (Object *)p_player->get("body");
	Skeleton3D *skeleton = body != nullptr ? Object::cast_to<Skeleton3D>((Object *)body->get("skeleton")) : nullptr;
	return skeleton != nullptr ? Object::cast_to<FootIKV2Modifier>(skeleton->get_node_or_null(NodePath("FootIKV2"))) : nullptr;
}

Ref<FootIKV2LedgeNative> ledge_of(FootIKV2Modifier *p_v2) {
	return p_v2 != nullptr ? p_v2->get_ledge() : Ref<FootIKV2LedgeNative>();
}
} // namespace

void PlayerLedgeNudgeNative::_bind_methods() {
	ClassDB::bind_static_method("PlayerLedgeNudgeNative", D_METHOD("nudge", "player", "delta"), &PlayerLedgeNudgeNative::nudge);
	ClassDB::bind_static_method("PlayerLedgeNudgeNative", D_METHOD("speed", "player", "ground_speed"), &PlayerLedgeNudgeNative::speed);
	ClassDB::bind_static_method("PlayerLedgeNudgeNative", D_METHOD("input", "player", "move_input"), &PlayerLedgeNudgeNative::input);
}

bool PlayerLedgeNudgeNative::nudge(Object *p_player, double p_delta) {
	FootIKV2Modifier *v2 = v2_of(p_player);
	CharacterBody3D *player = Object::cast_to<CharacterBody3D>(p_player);
	if (player == nullptr || v2 == nullptr || !v2->get_enabled()) {
		return false;
	}
	Ref<FootIKV2LedgeNative> ledge = ledge_of(v2);
	if (ledge.is_null()) {
		return false;
	}
	const Vector3 push = v2->ledge_push();
	const Vector2 smoothed = (Vector2)player->get("_smoothed_input_dir");
	Object *stair_controller = (Object *)player->get("_stair_controller");
	const bool climbing = stair_controller != nullptr && (bool)stair_controller->call("is_climbing");
	const Basis body_basis = player->get_global_basis();
	if (push.is_zero_approx() || !player->is_on_floor() || !smoothed.is_zero_approx() || climbing) {
		ledge->set_step(Vector3(), body_basis);
		return true;
	}
	Vector3 taken;
	// The way along the floor (uphill on a ramp is blocked for a flat push), the straight way first, then each horizontal axis alone if a riser or a wall is in the way.
	const Vector3 floor_normal = player->get_floor_normal();
	const Vector3 ways[3] = { push, Vector3(push.x, 0.0f, 0.0f), Vector3(0.0f, 0.0f, push.z) };
	for (const Vector3 &way : ways) {
		if (way.is_zero_approx()) {
			continue;
		}
		const Vector3 along = (way - floor_normal * way.dot(floor_normal)).normalized() * (real_t)(SPEED * p_delta);
		if (player->move_and_collide(along).is_null()) {
			taken = way;
			break;
		}
	}
	ledge->set_step(taken, body_basis);
	return true;
}

double PlayerLedgeNudgeNative::speed(Object *p_player, double p_ground_speed) {
	Ref<FootIKV2LedgeNative> ledge = ledge_of(v2_of(p_player));
	return ledge.is_valid() && ledge->get_stepping() ? SPEED : p_ground_speed;
}

Vector2 PlayerLedgeNudgeNative::input(Object *p_player, const Vector2 &p_move_input) {
	Ref<FootIKV2LedgeNative> ledge = ledge_of(v2_of(p_player));
	return ledge.is_valid() && ledge->get_stepping() ? ledge->get_step_input() : p_move_input;
}

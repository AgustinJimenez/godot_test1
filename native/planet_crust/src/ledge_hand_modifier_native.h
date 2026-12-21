#pragma once

// actors/player/climb/ledge_hand_modifier.gd in native code (PlayerLedgeHandModifier): the hands on a ledge. It runs after PlayerHandHoldIKModifier (which puts
// the wrists where they belong). `hook` 1: the hand hooks the ledge from the front, as a hanging climber does: the palm against the wall's face below the lip,
// the knuckles at the lip, the fingers bent over it and lying on the top pointing away from the player, the thumb against the face. `hook` 0: palm down on the
// top, fingers pointing away (the push of the pull-up). Between them the hand turns from one to the other. Every finger joint is one finger-radius off the
// surface it lies on (the skin touches it: no gap, no clipping). `amount` (0..1) fades it in and out; `plane_y` is the top's height (world), `normal` the
// horizontal direction out of the wall (toward the player), `lip` a point on the lip (the wall's face plane goes through it).
// The hand IK it follows (`hold`) and the body (`player_body`) stay GDScript objects, so they are read through their properties and methods.

#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/skeleton_modifier3d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <map>
#include <vector>
#include <utility>

namespace godot {

class PlayerLedgeHandModifier : public SkeletonModifier3D {
	GDCLASS(PlayerLedgeHandModifier, SkeletonModifier3D)

protected:
	static void _bind_methods();

public:
	static constexpr double TOE_TIP_CLEARANCE = 0.012; // m the toe tip's bone is kept off the wall's face (the skin is about that round it)
	static constexpr double TOE_BASE_CLEARANCE = 0.02;
	static constexpr double FOOT_DROOP = 0.45; // rad a dangling foot droops, toes down
	static constexpr double PITCH_FOLLOW = 0.5; // the share of the way to the new pitch taken each pass
	static constexpr double PITCH_UP_RATE = 0.35; // rad a pass the foot may pitch up (and half that back down)
	static constexpr double SKIN_GAP = 0.001; // m kept between the skin and the surface (a touch, not a push)
	static constexpr double MAX_TURN = 0.6; // rad a hand may turn between two passes
	static constexpr double FINGER_TURN = 0.5; // rad a finger bone may turn between two passes
	static constexpr double PALM_SKIN = 0.018; // m from the bone plane to the palm's surface (PlayerHandHoldIKModifier.PALM_SKIN)

	Object *hold = nullptr; // PlayerHandHoldIKModifier
	Object *player_body = nullptr; // PlayerBody
	double amount = 0.0; // set from the hand IK's weight each pass while the climb feeds a ledge (`active_until_frame`)
	int64_t active_until_frame = 0;
	double plane_y = 0.0;
	Vector3 normal = Vector3(0, 0, 1);
	Vector3 lip;
	Dictionary plane_y_side; // side -> the height of the top that hand lies on (a hop: the hands are on different edges), absent: `plane_y`
	Dictionary lip_side; // side -> the lip point of the edge that hand holds
	double hook = 1.0;
	double head_yaw = 0.0; // rad the head and neck are turned about the vertical (positive to the left): the look toward the reaching hand
	double head_pitch = 0.0; // rad the head is lifted (positive up)
	double dangle = 0.0; // 0..1: how much the legs dangle (hanging still) rather than stand on the wall
	Array sides;
	Dictionary debug_gap; // "side/finger" -> the lowest skin-to-surface distance of that finger after the pass (m; negative: inside the ledge)
	Dictionary debug_pose; // "side/finger" -> the chain's joints [world position] after the pass
	Dictionary debug_toe; // side -> [pitch applied (rad), the toe tip's distance to the wall face after (m)]
	Dictionary debug_palm; // side -> the palm's distance to the wall's face (hooked) (m)

	PlayerLedgeHandModifier();

	void _process_modification_with_delta(double p_delta) override;

	Object *get_hold() const { return hold; }
	void set_hold(Object *p_hold) { hold = p_hold; }
	Object *get_player_body() const { return player_body; }
	void set_player_body(Object *p_body) { player_body = p_body; }
	double get_amount() const { return amount; }
	void set_amount(double p_value) { amount = p_value; }
	int64_t get_active_until_frame() const { return active_until_frame; }
	void set_active_until_frame(int64_t p_value) { active_until_frame = p_value; }
	double get_plane_y() const { return plane_y; }
	void set_plane_y(double p_value) { plane_y = p_value; }
	Vector3 get_normal() const { return normal; }
	void set_normal(const Vector3 &p_value) { normal = p_value; }
	Vector3 get_lip() const { return lip; }
	void set_lip(const Vector3 &p_value) { lip = p_value; }
	Dictionary get_plane_y_side() const { return plane_y_side; }
	void set_plane_y_side(const Dictionary &p_value) { plane_y_side = p_value; }
	Dictionary get_lip_side() const { return lip_side; }
	void set_lip_side(const Dictionary &p_value) { lip_side = p_value; }
	double get_hook() const { return hook; }
	void set_hook(double p_value) { hook = p_value; }
	double get_head_yaw() const { return head_yaw; }
	void set_head_yaw(double p_value) { head_yaw = p_value; }
	double get_head_pitch() const { return head_pitch; }
	void set_head_pitch(double p_value) { head_pitch = p_value; }
	double get_dangle() const { return dangle; }
	void set_dangle(double p_value) { dangle = p_value; }
	Array get_sides() const { return sides; }
	void set_sides(const Array &p_value) { sides = p_value; }
	Dictionary get_debug_gap() const { return debug_gap; }
	void set_debug_gap(const Dictionary &p_value) { debug_gap = p_value; }
	Dictionary get_debug_pose() const { return debug_pose; }
	void set_debug_pose(const Dictionary &p_value) { debug_pose = p_value; }
	Dictionary get_debug_toe() const { return debug_toe; }
	void set_debug_toe(const Dictionary &p_value) { debug_toe = p_value; }
	Dictionary get_debug_palm() const { return debug_palm; }
	void set_debug_palm(const Dictionary &p_value) { debug_palm = p_value; }

private:
	std::map<int, std::pair<Basis, uint64_t>> last_bone_; // bone -> [basis, frame] this modifier left last pass
	std::map<String, std::pair<Basis, uint64_t>> last_hand_; // side -> the hand's basis (skeleton space) this modifier left last pass, and its frame
	std::map<String, double> foot_pitch_; // side -> the pitch applied last pass (rad)

	StringName bone_name(const StringName &p_role) const;
	void stay_last(Skeleton3D *p_skel);
	void head(Skeleton3D *p_skel);
	void hand(Skeleton3D *p_skel, const StringName &p_side);
	void orient_hand(Skeleton3D *p_skel, const StringName &p_side, const Vector3 &p_up, const Vector3 &p_away);
	static Quaternion turn_for(const Vector3 &p_fingers, const Vector3 &p_palm_now, const Vector3 &p_aim, const Vector3 &p_facing);
	void lay(Skeleton3D *p_skel, int p_bone, int p_child, const Vector3 &p_along, const Vector3 &p_n, double p_child_height);
	static double lowest(Skeleton3D *p_skel, const std::vector<int> &p_chain, const Vector3 &p_n, double p_plane, double p_radius, const Vector3 &p_toward, double p_face);
	void foot(Skeleton3D *p_skel, const StringName &p_side);
	static double clear_angle(const Vector3 &p_ankle, const Vector3 &p_toe_at, const Vector3 &p_tip_at, const Vector3 &p_axis, double p_sign, const Vector3 &p_toward, double p_face);
	static bool clear(const Vector3 &p_ankle, const Vector3 &p_toe_at, const Vector3 &p_tip_at, const Vector3 &p_axis, double p_angle, const Vector3 &p_toward, double p_face);
};

} // namespace godot

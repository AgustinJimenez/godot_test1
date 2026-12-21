#pragma once

// PlayerHandHoldIKModifier in C++ (it was actors/player/climb/hand_hold_ik_modifier.gd): reaches the hands (and feet) to world-space hold points (a ledge, wall
// bricks, balance arms) with the same two-bone solve as the legs, and closes the fingers round the item in the hand. Runs after the animation as a
// SkeletonModifier3D. The names of the fields and methods are the script's (the labs and the item hands read them): the underscore ones are exposed too.
//
// The code follows the script function for function. The parts that were native before (the elbow search, the grip decisions, the hand's skin, the thumb's
// pose) are still those classes, reached by name. Constants and fields are generated from the script's declarations (hand_hold_ik_consts.inc and
// hand_hold_ik_fields.inc, by gen_hand_consts.py), so a value is never typed twice. The labs' SURFCMP diagnostic (the script's own answer against the native one)
// and the dead alternatives the script kept behind `CLOSE_LIKE_A_FIST` (wrap angles) were not carried over.

#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/skeleton_modifier3d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/string_name.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <initializer_list>
#include <utility>
#include <vector>

#include "hand_hold_ik_util.h"

namespace godot {

inline Array arr(std::initializer_list<Variant> p_items) {
	Array a;
	for (const Variant &v : p_items) {
		a.push_back(v);
	}
	return a;
}

inline Dictionary dict(std::initializer_list<std::pair<Variant, Variant>> p_items) {
	Dictionary d;
	for (const auto &kv : p_items) {
		d[kv.first] = kv.second;
	}
	return d;
}

#include "hand_hold_ik_fields.inc"

class PlayerHandHoldIKModifier : public SkeletonModifier3D {
	GDCLASS(PlayerHandHoldIKModifier, SkeletonModifier3D)

public:
	// ---- constants (generated from the script's by gen_hand_consts.py)
#include "hand_hold_ik_consts.inc"
	static constexpr double ITEM_COLLIDER_MARGIN = 0.08;

	struct FingerLine {
		Vector3 from, to;
		double room;
	};

private:
#define HH_DECLARE(T, N, VT, D) T N = D;
	HH_FIELDS(HH_DECLARE)
#undef HH_DECLARE

public:
	// ---- core (hand_hold_ik_native.cpp)
	bool has_body() const;
	int bone_of(Skeleton3D *p_skel, const String &p_role);
	int arm_bone(const StringName &p_side, int p_index);
	bool has_arm(const StringName &p_side);
	static Array default_digits();
	void find_bones();
	void modify(double p_delta);
	Vector3 reach(Skeleton3D *p_skel, const Array &p_bones, const Vector3 &p_target, double p_amount, const Vector3 &p_way, const Vector3 &p_rest_pole, bool p_limited);
	Vector3 best_elbow(Skeleton3D *p_skel, const Vector3 &p_root, const Vector3 &p_wrist, double p_upper, double p_lower, const Vector3 &p_way, const Vector3 &p_solver_elbow);
	void turn_palm_to(Skeleton3D *p_skel, const StringName &p_side);
	void aim_palm(Skeleton3D *p_skel, const StringName &p_side, double p_amount);
	void roll_palm(Skeleton3D *p_skel, const StringName &p_side, double p_amount);
	Vector3 fingers_direction(Skeleton3D *p_skel, const StringName &p_side);
	Vector3 knuckle_at(Skeleton3D *p_skel, int p_knuckle, int p_hand);
	Vector3 palm_normal(Skeleton3D *p_skel, const StringName &p_side);
	void limit_turn(Skeleton3D *p_skel, int p_bone);
	void aim(Skeleton3D *p_skel, int p_bone, int p_child, const Vector3 &p_target);
	void ensure_spine(Skeleton3D *p_skel);
	void turn_spine(Skeleton3D *p_skel);
	void lean_spine(Skeleton3D *p_skel);
	void drop_hips(Skeleton3D *p_skel);
	Vector3 virtual_tip(Skeleton3D *p_skel, const HHChain &p_chain);
	Vector3 thumb_tip(Skeleton3D *p_skel, const HHChain &p_chain);

	// ---- grip (hand_hold_ik_grip_native.cpp)
	void grip_fingers(Skeleton3D *p_skel, const StringName &p_side);
	void spread_apart(Skeleton3D *p_skel);
	void spread_apart_native(const Dictionary &p_clip, double p_thumb_depth);
	Dictionary item_closures();
	void refine_closures(Skeleton3D *p_skel, const Vector3 &p_center, const Vector3 &p_half_axis);
	bool refine_joints(Skeleton3D *p_skel, const String &p_finger, const Vector3 &p_center, const Vector3 &p_half_axis);
	Dictionary logic_constants();
	bool logic_available();
	Dictionary refine_joints_native(Skeleton3D *p_skel, const String &p_finger, const Array &p_near, const Array &p_in_palm);
	bool refine_joints_apply(Skeleton3D *p_skel, const String &p_finger, const Dictionary &p_step);
	double joint_bend(Skeleton3D *p_skel, const String &p_finger, int p_k);
	void thumb_step(Skeleton3D *p_skel, const Vector3 &p_center, const Vector3 &p_half_axis);
	bool thumb_out_of_palm(Skeleton3D *p_skel, const Array &p_near);
	Dictionary thumb_state_input(const Dictionary &p_extra);
	bool apply_thumb_state(const Dictionary &p_answer);
	bool thumb_open_sunk(const Array &p_near, double p_speed);
	bool refine_thumb(Skeleton3D *p_skel, const Vector3 &p_center, const Vector3 &p_half_axis);
	int shaft_search_step(Skeleton3D *p_skel, const Vector3 &p_center, const Vector3 &p_half_axis);
	void apply_shaft_answer(const Dictionary &p_answer);
	void lay_thumb_on_shaft(Skeleton3D *p_skel, const Vector3 &p_center, const Vector3 &p_half_axis);
	bool refine_thumb_hinge(Skeleton3D *p_skel, const Array &p_near);
	void guard_thumb(Skeleton3D *p_skel, const Vector3 &p_center, const Vector3 &p_half_axis);
	double hinge_angle(const Vector3 &p_from, const Vector3 &p_to, const Vector3 &p_axis);
	void spread_finger(Skeleton3D *p_skel, int p_knuckle, int p_next_joint, const Vector3 &p_normal, const Vector3 &p_across, double p_angle);
	double surface(const Vector3 &p_point, const Vector3 &p_center, const Vector3 &p_half_axis);
	Array segment_gaps(Skeleton3D *p_skel, const HHChain &p_chain, const String &p_finger, const Vector3 &p_center, const Vector3 &p_half_axis);
	double skin_penetration(Skeleton3D *p_skel, const HHChain &p_chain, const String &p_finger, const Vector3 &p_center, const Vector3 &p_half_axis);
	void record_finger(Skeleton3D *p_skel, int p_hand, const HHChain &p_chain, const String &p_finger);
	double shape_distance(const Vector3 &p_point, const Vector3 &p_center, const Vector3 &p_half_axis);
	void close_until_contact(const Vector3 *p_points, const Vector3 &p_axis, const double *p_caps, const Array &p_fist, const Vector3 &p_center, const Vector3 &p_half_axis, double p_contact, double *r_angles);
	PackedFloat32Array wrap_distances(const Vector3 *p_points, const Vector3 &p_axis, const double *p_angles, const Vector3 &p_center, const Vector3 &p_half_axis);
	void thumb_to_surface(Skeleton3D *p_skel, const HHChain &p_chain, const Vector3 &p_center, const Vector3 &p_half_axis, const Transform3D &p_hand_pose);
	Dictionary thumb_constants();
	Dictionary thumb_inputs(Skeleton3D *p_skel, const HHChain &p_chain, const Vector3 &p_center, const Vector3 &p_half_axis, const Transform3D &p_hand_pose);
	void thumb_apply(const HHChain &p_chain, const Dictionary &p_answer);
	Array bone_gaps(Skeleton3D *p_skel, const String &p_finger, const Vector3 &p_center, const Vector3 &p_half_axis);

	// ---- skin and hand (hand_hold_ik_skin_native.cpp)
	void relieve_fist(Skeleton3D *p_skel);
	bool tip_under_thumb(const String &p_key, const Array &p_where, const String &p_finger);
	Array palm_surface(Skeleton3D *p_skel, const Vector3 &p_palm_n, Dictionary &p_skinning_of);
	Dictionary skin_parts(Skeleton3D *p_skel, const Array &p_only_pairs);
	Dictionary skin_clip_pairs(const Dictionary &p_parts, double p_reach, const Array &p_only_pairs);
	void ensure_hand_skin(Skeleton3D *p_skel);
	void build_native_contact();
	Array contact_poses(Skeleton3D *p_skel);
	void relax_hand(Skeleton3D *p_skel, const StringName &p_side, double p_amount, const Dictionary &p_held_closures);
	Dictionary relax_inputs(Skeleton3D *p_skel, const StringName &p_side, double p_amount, const Dictionary &p_held_closures);
	void warm_up();
	void add_metacarpals();
	bool under_neighbour(Skeleton3D *p_skel, const String &p_finger);
	Transform3D bone_skinning(Skeleton3D *p_skel, const Array &p_influence, Dictionary &p_cache);
	bool is_metacarpal(int p_bone);
	void close_thumb(Skeleton3D *p_skel, const StringName &p_side, double p_weight);
	double thumb_flesh(double p_along);
	void push_thumb_off_fingers(Vector3 *p, const double *p_lengths, const std::vector<FingerLine> &p_finger_lines);

protected:
	static void _bind_methods();

public:
	PlayerHandHoldIKModifier();

#define HH_ACCESSOR(T, N, VT, D) \
	T get_##N() const { return N; } \
	void set_##N(const T &p_value) { N = p_value; }
	HH_FIELDS(HH_ACCESSOR)
#undef HH_ACCESSOR

	void _process_modification_with_delta(double p_delta) override;

	double palm_length();
	double arm_reach();
	double shoulder_height();
	void set_item_shape(const StringName &p_item_id, Object *p_model, bool p_hull_inside = true);
	Dictionary contact_arrays();
	bool has_native_contact() const;
	Array skinned_finger(Skeleton3D *p_skel, const String &p_finger, const Dictionary &p_skinning_of = Dictionary());
	Dictionary palm_clipping(Skeleton3D *p_skel, const Array &p_digits);
	Dictionary thumb_into_fingers(Skeleton3D *p_skel);
	Dictionary skin_clipping(Skeleton3D *p_skel, double p_reach, const Array &p_only_pairs);
	Dictionary contact_report(Skeleton3D *p_skel, double p_touch);
	Dictionary grip_coverage(Skeleton3D *p_skel, const Vector3 &p_center, const Vector3 &p_half_axis, double p_touch);
	static Dictionary palm_frame_rest(Skeleton3D *p_skel, Object *p_body);

	// the helpers the labs call (names as the script had them)
	void _ensure_hand_skin(Skeleton3D *p_skel) { ensure_hand_skin(p_skel); }
	double _surface(const Vector3 &p_point, const Vector3 &p_center, const Vector3 &p_half_axis) { return surface(p_point, p_center, p_half_axis); }
	Vector3 _virtual_tip(Skeleton3D *p_skel, const Array &p_chain) {
		HHChain chain;
		for (int i = 0; i < p_chain.size(); i++) {
			chain.push_back(int(p_chain[i]));
		}
		return virtual_tip(p_skel, chain);
	}
	Vector3 _palm_normal(Skeleton3D *p_skel, const StringName &p_side) { return palm_normal(p_skel, p_side); }
	double _hinge_angle(const Vector3 &p_from, const Vector3 &p_to, const Vector3 &p_axis) { return hinge_angle(p_from, p_to, p_axis); }
	void _warm_up() { warm_up(); }
	Vector3 _fingers_direction(Skeleton3D *p_skel, const StringName &p_side) { return fingers_direction(p_skel, p_side); }
	Array skinned_finger_of(Skeleton3D *p_skel, const String &p_finger) { return skinned_finger(p_skel, p_finger); }
	Dictionary palm_clipping_of(Skeleton3D *p_skel, const Array &p_digits) { return palm_clipping(p_skel, p_digits.is_empty() ? default_digits() : p_digits); }
	Dictionary skin_clipping_of(Skeleton3D *p_skel, double p_reach, const Array &p_pairs) { return skin_clipping(p_skel, p_reach, p_pairs); }
	Dictionary grip_coverage_of(Skeleton3D *p_skel, const Vector3 &p_center, const Vector3 &p_half_axis, double p_touch) { return grip_coverage(p_skel, p_center, p_half_axis, p_touch); }

	// constants other scripts read
	static double arm_back_max() { return ARM_BACK_MAX; }
	static double arm_up_max() { return ARM_UP_MAX; }
	static double arm_out_max() { return ARM_OUT_MAX; }
	static double arm_across_max() { return ARM_ACROSS_MAX; }
	static double close_limit() { return CLOSE_LIMIT; }
	static double palm_gap() { return PALM_GAP; }
	static double palm_shift() { return PALM_SHIFT; }
	static double palm_skin() { return PALM_SKIN; }
	static double relax_scale_default() { return RELAX_SCALE_DEFAULT; }
	static Dictionary finger_radius_table() { return FINGER_RADIUS(); }
	static Dictionary fist_flexion_table() { return FIST_FLEXION(); }
	static Dictionary relax_flexion_table() { return RELAX_FLEXION(); }
};

} // namespace godot

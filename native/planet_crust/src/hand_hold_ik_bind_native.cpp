#include "hand_hold_ik_native.h"

#include <godot_cpp/core/class_db.hpp>

using namespace godot;

void PlayerHandHoldIKModifier::_bind_methods() {
#define HH_BIND(T, N, VT, D) \
	ClassDB::bind_method(D_METHOD("get_" #N), &PlayerHandHoldIKModifier::get_##N); \
	ClassDB::bind_method(D_METHOD("set_" #N, "value"), &PlayerHandHoldIKModifier::set_##N); \
	ADD_PROPERTY(PropertyInfo(VT, #N, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR | PROPERTY_USAGE_NIL_IS_VARIANT), "set_" #N, "get_" #N);
	HH_FIELDS(HH_BIND)
#undef HH_BIND

	ClassDB::bind_method(D_METHOD("palm_length"), &PlayerHandHoldIKModifier::palm_length);
	ClassDB::bind_method(D_METHOD("arm_reach"), &PlayerHandHoldIKModifier::arm_reach);
	ClassDB::bind_method(D_METHOD("shoulder_height"), &PlayerHandHoldIKModifier::shoulder_height);
	ClassDB::bind_method(D_METHOD("set_item_shape", "item_id", "model", "hull_inside"), &PlayerHandHoldIKModifier::set_item_shape, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("contact_arrays"), &PlayerHandHoldIKModifier::contact_arrays);
	ClassDB::bind_method(D_METHOD("has_native_contact"), &PlayerHandHoldIKModifier::has_native_contact);
	ClassDB::bind_method(D_METHOD("skinned_finger", "skel", "finger", "skinning_of"), &PlayerHandHoldIKModifier::skinned_finger, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("palm_clipping", "skel", "digits"), &PlayerHandHoldIKModifier::palm_clipping_of, DEFVAL(Array()));
	ClassDB::bind_method(D_METHOD("thumb_into_fingers", "skel"), &PlayerHandHoldIKModifier::thumb_into_fingers);
	ClassDB::bind_method(D_METHOD("skin_clipping", "skel", "reach", "only_pairs"), &PlayerHandHoldIKModifier::skin_clipping_of, DEFVAL(0.012), DEFVAL(Array()));
	ClassDB::bind_method(D_METHOD("contact_report", "skel", "touch"), &PlayerHandHoldIKModifier::contact_report);
	ClassDB::bind_method(D_METHOD("grip_coverage", "skel", "center", "half_axis", "touch"), &PlayerHandHoldIKModifier::grip_coverage_of, DEFVAL(0.002));
	ClassDB::bind_static_method("PlayerHandHoldIKModifier", D_METHOD("palm_frame_rest", "skel", "body"), &PlayerHandHoldIKModifier::palm_frame_rest);

	ClassDB::bind_method(D_METHOD("_ensure_hand_skin", "skel"), &PlayerHandHoldIKModifier::_ensure_hand_skin);
	ClassDB::bind_method(D_METHOD("_surface", "point", "center", "half_axis"), &PlayerHandHoldIKModifier::_surface);
	ClassDB::bind_method(D_METHOD("_virtual_tip", "skel", "chain"), &PlayerHandHoldIKModifier::_virtual_tip);
	ClassDB::bind_method(D_METHOD("_palm_normal", "skel", "side"), &PlayerHandHoldIKModifier::_palm_normal);
	ClassDB::bind_method(D_METHOD("_hinge_angle", "from", "to", "axis"), &PlayerHandHoldIKModifier::_hinge_angle);
	ClassDB::bind_method(D_METHOD("_warm_up"), &PlayerHandHoldIKModifier::_warm_up);
	ClassDB::bind_method(D_METHOD("_fingers_direction", "skel", "side"), &PlayerHandHoldIKModifier::_fingers_direction);

	ClassDB::bind_static_method("PlayerHandHoldIKModifier", D_METHOD("arm_back_max"), &PlayerHandHoldIKModifier::arm_back_max);
	ClassDB::bind_static_method("PlayerHandHoldIKModifier", D_METHOD("arm_up_max"), &PlayerHandHoldIKModifier::arm_up_max);
	ClassDB::bind_static_method("PlayerHandHoldIKModifier", D_METHOD("arm_out_max"), &PlayerHandHoldIKModifier::arm_out_max);
	ClassDB::bind_static_method("PlayerHandHoldIKModifier", D_METHOD("arm_across_max"), &PlayerHandHoldIKModifier::arm_across_max);
	ClassDB::bind_static_method("PlayerHandHoldIKModifier", D_METHOD("close_limit"), &PlayerHandHoldIKModifier::close_limit);
	ClassDB::bind_static_method("PlayerHandHoldIKModifier", D_METHOD("palm_gap"), &PlayerHandHoldIKModifier::palm_gap);
	ClassDB::bind_static_method("PlayerHandHoldIKModifier", D_METHOD("palm_shift"), &PlayerHandHoldIKModifier::palm_shift);
	ClassDB::bind_static_method("PlayerHandHoldIKModifier", D_METHOD("palm_skin"), &PlayerHandHoldIKModifier::palm_skin);
	ClassDB::bind_static_method("PlayerHandHoldIKModifier", D_METHOD("relax_scale_default"), &PlayerHandHoldIKModifier::relax_scale_default);
	ClassDB::bind_static_method("PlayerHandHoldIKModifier", D_METHOD("finger_radius_table"), &PlayerHandHoldIKModifier::finger_radius_table);
	ClassDB::bind_static_method("PlayerHandHoldIKModifier", D_METHOD("fist_flexion_table"), &PlayerHandHoldIKModifier::fist_flexion_table);
	ClassDB::bind_static_method("PlayerHandHoldIKModifier", D_METHOD("relax_flexion_table"), &PlayerHandHoldIKModifier::relax_flexion_table);
}

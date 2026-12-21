#pragma once

// Arms that do not go through the body. ArmClearance is a SkeletonModifier3D every human avatar carries (HumanAvatar.build installs it, like KneeCorrective):
// after the animation (and the modifiers before it) it tests points of each arm (the middle of the upper arm, the elbow, the middle of the forearm, the wrist,
// the hand and the fingertips) against capsules of the body (the pelvis, both thighs and shins, the lower torso) and, where a point is inside one, turns the
// arm's bones a little (a least-squares rotation per bone, a few iterations from the hand up to the shoulder) until it is out, with a limit per bone so an
// elbow does not fold sideways. The correction is a rotation in each bone's own frame, so it follows any pose: it attacks quickly and releases smoothly (both eased: a hand never pops).
// Sizes come from the rig's own leg length, so it holds for any height. `influence` (SkeletonModifier3D) blends the whole effect.

#include <godot_cpp/classes/skeleton_modifier3d.hpp>
#include <godot_cpp/variant/quaternion.hpp>
#include <godot_cpp/variant/vector3.hpp>

namespace godot {

class ArmClearance : public SkeletonModifier3D {
	GDCLASS(ArmClearance, SkeletonModifier3D)

	struct Capsule {
		Vector3 a, b;
		double radius = 0.0;
	};

	bool set_up = false;
	bool usable = false;
	int hips = -1, spine = -1, spine1 = -1;
	int up_leg[2] = { -1, -1 }, leg[2] = { -1, -1 }, foot[2] = { -1, -1 };
	int arm[2] = { -1, -1 }, fore[2] = { -1, -1 }, hand[2] = { -1, -1 }, finger[2] = { -1, -1 };
	int tips[2][5] = { { -1, -1, -1, -1, -1 }, { -1, -1, -1, -1, -1 } }; // the end bone of each finger (thumb, index, middle, ring, pinky): where the fingers really are, curled or not
	double scale = 1.0; // the rig's leg length over a human's 0.86 m
	Quaternion previous[2][3]; // last frame's correction per side and joint (arm, forearm, hand), in the bone's own frame
	int thumb[2][3] = { { -1, -1, -1 }, { -1, -1, -1 } }; // the three thumb bones per side: the thumb is turned on its own, after the arm, so the arm never has to carry it out of the leg
	Quaternion thumb_previous[2][3];
	Vector3 thumb_state[2][3]; // the thumb's correction as a rotation vector (axis x angle) and its velocity: a critically damped spring, so it starts and stops without a jolt
	Vector3 thumb_velocity[2][3];
	double thumb_radius = 0.06; // metres (× the rig scale): the thumb's thickness plus a margin; the tip bone is the middle of the thumb's end
	double max_thumb_deg = 60.0; // per thumb joint
	double thumb_omega = 10.0; // 1/s: the spring's stiffness (about 100 ms to settle); lower is softer and lets more of the leg through (20 cleared more but moved the thumb 1.5 cm per frame)
	double thumb_attack_rate = 8.0; // 1/s: the thumb eases slower than the arm: three joints turn together and a few degrees each move the tip by centimetres
	double thumb_release_rate = 5.0;

	double clearance = 0.006;
	double body_scale = 0.92; // × the body capsules' radii
	double arm_scale = 0.7; // × the radii of the points tested on the arm
	double attack_rate = 20.0; // 1/s: how fast a correction grows when the arm needs it (a time constant of 50 ms: 30 hid nothing but still popped a hand by 0.9 cm in a frame, 12 left it 3 cm inside the thigh)
	double release_rate = 10.0; // 1/s: how fast a correction fades once the arm no longer needs it
	double max_arm_deg = 45.0;
	double max_fore_deg = 25.0;
	double max_hand_deg = 35.0;
	double last_push = 0.0; // metres: the deepest point found inside the body before the correction
	double last_correction_deg = 0.0;
	double last_residual = 0.0; // metres still inside the body after the correction
	double peak_residual = 0.0;
	double peak_push = 0.0; // the deepest point since the last reset_peak() (the measuring tools read it after a whole clip)
	double peak_correction_deg = 0.0;

	void setup(Skeleton3D *p_skeleton);
	Vector3 push_of(const Vector3 &p_point, double p_radius, bool p_torso, const Capsule *p_capsules, int p_count, const Vector3 &p_center) const;

protected:
	static void _bind_methods();

public:
	void _process_modification_with_delta(double p_delta) override;

	void set_body_scale(double p_value) { body_scale = p_value; }
	double get_body_scale() const { return body_scale; }
	void set_arm_scale(double p_value) { arm_scale = p_value; }
	double get_arm_scale() const { return arm_scale; }
	void set_clearance(double p_value) { clearance = p_value; }
	double get_clearance() const { return clearance; }
	void set_thumb_radius(double p_value) { thumb_radius = p_value; }
	double get_thumb_radius() const { return thumb_radius; }
	void set_max_thumb_deg(double p_value) { max_thumb_deg = p_value; }
	double get_max_thumb_deg() const { return max_thumb_deg; }
	void set_thumb_omega(double p_value) { thumb_omega = p_value; }
	double get_thumb_omega() const { return thumb_omega; }
	void set_thumb_attack_rate(double p_value) { thumb_attack_rate = p_value; }
	double get_thumb_attack_rate() const { return thumb_attack_rate; }
	void set_thumb_release_rate(double p_value) { thumb_release_rate = p_value; }
	double get_thumb_release_rate() const { return thumb_release_rate; }
	void set_attack_rate(double p_value) { attack_rate = p_value; }
	double get_attack_rate() const { return attack_rate; }
	void set_release_rate(double p_value) { release_rate = p_value; }
	double get_release_rate() const { return release_rate; }
	void set_max_arm_deg(double p_value) { max_arm_deg = p_value; }
	double get_max_arm_deg() const { return max_arm_deg; }
	void set_max_fore_deg(double p_value) { max_fore_deg = p_value; }
	double get_max_fore_deg() const { return max_fore_deg; }
	void set_max_hand_deg(double p_value) { max_hand_deg = p_value; }
	double get_max_hand_deg() const { return max_hand_deg; }
	double get_last_push() const { return last_push; }
	double get_last_correction_deg() const { return last_correction_deg; }
	double get_peak_push() const { return peak_push; }
	double get_peak_correction_deg() const { return peak_correction_deg; }
	double get_peak_residual() const { return peak_residual; }
	void reset_peak() { peak_push = 0.0; peak_correction_deg = 0.0; peak_residual = 0.0; }
};

} // namespace godot

extends RefCounted
## The pose fault test of one leg, for the checks. (The per-leg description written to the trace is native: LabFootProbe::describe_pose.)

const BEHIND_LIMIT := 0.05 # (was 0.045 until 2026-11-30: the --temp-walk lane now really climbs the 0.20 m stair, and its first step-up measures 4.6-4.7 cm at 25 deg flexion; a wrong-way knee is ~0.2 m) m the knee may sit behind the hip-to-foot line (a knee bent the wrong way sits ~0.2 m behind; the ramp strafe measured 3.1-3.6 cm at 66 deg flexion, a knee turned sideways with the strafing foot)


## An anatomically impossible leg pose, as a failing 9.9 (0.0 = fine): the knee bent the WRONG WAY
## (behind the hip-to-foot line along the leg's own rest bend direction - not the body facing, which
## a foot turned to the side legitimately differs from), past the flexion cap, or the thigh past the
## swing cone (v1's hard limits, `foot_ik_joint_limit_check.gd`). 1 degree tolerance on the caps.
static func pose_fault(v2: FootIKV2Modifier, side: StringName) -> float:
	var leg: Dictionary = v2._legs[side]
	var pose: Dictionary = v2.final_pose
	if not (pose.has(int(leg["hip"])) and pose.has(int(leg["knee"])) and pose.has(int(leg["foot"]))):
		return 0.0
	var hip: Vector3 = (pose[int(leg["hip"])] as Transform3D).origin
	var thigh: Vector3 = (pose[int(leg["knee"])] as Transform3D).origin - hip
	var shank: Vector3 = (pose[int(leg["foot"])] as Transform3D).origin - hip - thigh
	var line: Vector3 = thigh + shank
	var off := thigh - line.normalized() * thigh.dot(line.normalized())
	var flexion := 180.0 - rad_to_deg((-thigh).angle_to(shank))
	var swing := rad_to_deg(Vector3.DOWN.angle_to(thigh.normalized()))
	var bend: Vector3 = v2.final_basis * (leg["rest_pole"] as Vector3)
	# the bend direction the solver promises: the rest pole projected off the hip-to-foot line
	var promised := bend - line.normalized() * bend.dot(line.normalized())
	var bad := promised.length() > 0.001 and -off.dot(promised.normalized()) > BEHIND_LIMIT
	bad = bad or (v2.max_knee_flexion_deg > 0.0 and flexion > v2.max_knee_flexion_deg + 1.0)
	bad = bad or (v2.max_hip_swing_deg > 0.0 and swing > v2.max_hip_swing_deg + 1.0)
	if bad and OS.get_environment("FOOT_IK_V2_FAULT_LOG") == "1":
		print("POSE_FAULT frame=%d side=%s behind=%.3f/%.3f flexion=%.1f/%.1f swing=%.1f/%.1f" % [Engine.get_physics_frames(), side, -off.dot(promised.normalized()) if promised.length() > 0.001 else 0.0, BEHIND_LIMIT, flexion, v2.max_knee_flexion_deg, swing, v2.max_hip_swing_deg])
	return 9.9 if bad else 0.0

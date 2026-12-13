extends SkeletonModifier3D
## Reel-only additions to the two in-place walks. The animated feet drive
## opposing shoulders and arms, even when a clip starts on the other foot.
const CLIPS := ["HY_Walk_Default_v2", "HY_Walk_Masculine_v2"]
const CONTROLS := {
	"arm": ["Arm swing", 0, 5, 0.1, 2.0, "%.1f°"],
	"spread": ["Swing variation", 0, 40, 1, 20, "±%d%%"],
	"torso": ["Torso turn", 0, 4, 0.1, 1.5, "%.1f°"],
	"head_sway": ["Head sway", 0, 5, 0.1, 1.4, "%.1f°"],
	"turn": ["Glance angle", 0, 25, 1, 10, "%.0f°"],
	"interval": ["Glance interval", 4, 24, 1, 10, "%.0f s"],
}

var settings: Dictionary
var _rng := RandomNumberGenerator.new()
var _bones := {}
var _left := Vector3.ZERO
var _forward := Vector3.ZERO
var _swing := 0.0
var _target := 0.0
var _change_in := 0.0
var _next := 0.0
var _direction := 1
var _elapsed := 0.0
var _angle := 0.0
var _stride := 0.0
const GLANCE_SECONDS := 2.4


func setup(roles: Dictionary, controls: Dictionary) -> void:
	settings = controls
	var skel := get_skeleton()
	for role: String in ["LeftFoot", "RightFoot", "LeftArm", "RightArm", "Spine1", "Neck"]:
		var bone := skel.find_bone(roles.get(role, ""))
		if bone < 0:
			return
		_bones[role] = bone
	var across := (skel.get_bone_global_rest(_bones.LeftArm).origin
			- skel.get_bone_global_rest(_bones.RightArm).origin)
	_forward = across.cross(Vector3.UP).normalized()
	_left = Vector3.UP.cross(_forward)


func reset() -> void:
	_elapsed = GLANCE_SECONDS
	_next = settings.interval
	_angle = 0.0
	_stride = 0.0
	_change_in = 0.0
	_swing = 0.0


func glance() -> void:
	if _elapsed < GLANCE_SECONDS:
		return
	_direction = 1 if _rng.randi_range(0, 1) else -1
	_elapsed = 0.0
	_next = settings.interval * _rng.randf_range(0.8, 1.2)


func sample(delta: float, key: String = "") -> void:
	if key == "reset":
		reset()
	if key == "interval":
		_next = settings.interval
	if key == "turn" and settings.turn > 0:
		glance()
	if delta > 0.0:
		_change_in -= delta
		if _change_in <= 0.0:
			_target = _rng.randf_range(-1.0, 1.0)
			_change_in = _rng.randf_range(1.2, 2.6)
		_swing = lerpf(_swing, _target, 1.0 - exp(-delta * 2.5))
		_next -= delta
		_elapsed += delta
		if _next <= 0.0:
			glance()
	var t := _elapsed / GLANCE_SECONDS
	_angle = _direction * settings.turn * smoothstep(0, 0.36, t) * (1.0 - smoothstep(0.55, 1, t))


func _arm_angle() -> float:
	return _stride * settings.arm * (1.0 + _swing * settings.spread * 0.01)


func _process_modification_with_delta(_delta: float) -> void:
	if _forward.is_zero_approx():
		return
	var skel := get_skeleton()
	var step := (skel.get_bone_global_pose(_bones.LeftFoot).origin
			- skel.get_bone_global_pose(_bones.RightFoot).origin)
	_stride = clampf(step.dot(_forward) / 0.7, -1.0, 1.0)
	var torso := skel.get_bone_global_pose(_bones.Spine1)
	var neck := skel.get_bone_global_pose(_bones.Neck)
	var left := skel.get_bone_global_pose(_bones.LeftArm)
	var right := skel.get_bone_global_pose(_bones.RightArm)
	var twist := Basis(Vector3.UP, deg_to_rad(_stride * settings.torso))
	torso.basis = twist * torso.basis
	skel.set_bone_global_pose(_bones.Spine1, torso)
	# Move the shoulder sockets with the chest, but keep the gaze and arm
	# directions independent of the extra twist to avoid pulling hands inward.
	neck.origin = torso.origin + twist * (neck.origin - torso.origin)
	neck.basis = Basis(Vector3.UP, deg_to_rad(_angle)) * neck.basis
	skel.set_bone_global_pose(_bones.Neck, neck)
	var swing := Basis(_left, deg_to_rad(_arm_angle()))
	left.origin = torso.origin + twist * (left.origin - torso.origin)
	right.origin = torso.origin + twist * (right.origin - torso.origin)
	left.basis = swing * left.basis
	right.basis = swing.inverse() * right.basis
	skel.set_bone_global_pose(_bones.LeftArm, left)
	skel.set_bone_global_pose(_bones.RightArm, right)


func readout() -> String:
	if _forward.is_zero_approx():
		return "Walk variation unavailable on this rig"
	var look := "Glances off" if settings.turn == 0 else "Next glance in %.1f s" % _next
	if _elapsed < GLANCE_SECONDS and settings.turn > 0:
		look = "Glance  %s  %.1f°" % ["Left" if _direction > 0 else "Right", absf(_angle)]
	return "Arm swing  L %+.1f°   R %+.1f°\nTorso turn  %+.1f°\n%s" % [
			_arm_angle(), -_arm_angle(), _stride * settings.torso, look]

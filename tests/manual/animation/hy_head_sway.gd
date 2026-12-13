extends SkeletonModifier3D
## Reel-only neck motion. The viewer owns the clock so a breath boundary,
## pause, or extra skeleton evaluation never restarts or advances the sway.

var _bone := -1
var _time := 0.0
var _degrees := Vector3.ZERO


func setup(roles: Dictionary) -> void:
	var skel := get_skeleton()
	_bone = skel.find_bone(roles.get("Neck", ""))
	if _bone < 0:
		_bone = skel.find_bone(roles.get("Head", ""))


func sample(delta: float, amplitude: float) -> void:
	_time += delta
	# Different periods keep the tilt, nod and sideways look out of sync.
	var yaw := 0.72 * sin(TAU * _time / 6.7) + 0.28 * sin(TAU * _time / 10.9)
	var tilt := 0.38 * sin(TAU * _time / 8.3)
	var nod := 0.24 * sin(TAU * _time / 5.3)
	_degrees = Vector3(nod, yaw, tilt) * amplitude


func _process_modification_with_delta(_delta: float) -> void:
	if _bone < 0 or _degrees.is_zero_approx():
		return
	var skel := get_skeleton()
	var pose := skel.get_bone_global_pose(_bone)
	pose.basis = Basis.from_euler(_degrees * (PI / 180.0)) * pose.basis
	skel.set_bone_global_pose(_bone, pose)


func readout() -> String:
	if _bone < 0:
		return "Head sway  Unavailable"
	var side := "Left" if _degrees.y > 0 else "Right"
	if absf(_degrees.y) < 0.05:
		side = "Center"
	return "Head sway  %s %.1f°    Tilt %.1f°" % [side, absf(_degrees.y), absf(_degrees.z)]

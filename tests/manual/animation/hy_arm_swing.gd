extends SkeletonModifier3D
## Idle preview only. Rotate about the shoulder line so the hands travel
## forward and back without pulling them inward toward the thighs.

var _arms: Array[int] = []
var _forearms: Array[int] = []
var _axis := Vector3.ZERO
var _time := 0.0
var _degrees := Vector2.ZERO
var _elbows := Vector2.ZERO


func setup(roles: Dictionary) -> void:
	var skel := get_skeleton()
	for side: String in ["Left", "Right"]:
		_arms.append(skel.find_bone(roles.get(side + "Arm", "")))
		_forearms.append(skel.find_bone(roles.get(side + "ForeArm", "")))
	if -1 not in _arms and -1 not in _forearms:
		var left := skel.get_bone_global_rest(_arms[0]).origin
		var right := skel.get_bone_global_rest(_arms[1]).origin
		_axis = (right - left).normalized()


func _swing(t: float, side: int) -> float:
	# A shared slow drift with a smaller independent movement on each side.
	var drift := sin(TAU * (t - 0.38 * side) / 5.7)
	var loose := sin(TAU * t / (3.4 + 0.6 * side) + side * 2.1)
	return 0.62 * drift + 0.38 * loose


func sample(delta: float, amplitude: float) -> void:
	_time += delta
	for side in 2:
		_degrees[side] = amplitude * _swing(_time, side)
		# Let the forearm follow the shoulder a little later.
		_elbows[side] = 0.65 * (amplitude * _swing(_time - 0.18, side) - _degrees[side])


func _process_modification_with_delta(_delta: float) -> void:
	if _axis.is_zero_approx() or (_degrees.is_zero_approx() and _elbows.is_zero_approx()):
		return
	var skel := get_skeleton()
	for side in 2:
		var arm := skel.get_bone_global_pose(_arms[side])
		var forearm := skel.get_bone_global_pose(_forearms[side])
		var swing := Basis(_axis, deg_to_rad(_degrees[side]))
		forearm.origin = arm.origin + swing * (forearm.origin - arm.origin)
		forearm.basis = Basis(_axis, deg_to_rad(_elbows[side])) * swing * forearm.basis
		arm.basis = swing * arm.basis
		skel.set_bone_global_pose(_arms[side], arm)
		skel.set_bone_global_pose(_forearms[side], forearm)


func readout() -> String:
	if _axis.is_zero_approx():
		return "Arm swing  Unavailable"
	return "Arm swing   L %+.1f°    R %+.1f°" % [_degrees.x, _degrees.y]

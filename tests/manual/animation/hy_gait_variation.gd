extends SkeletonModifier3D
## Reel-only variation for looping gait clips (a jog, a sprint): the clip repeats exactly every stride pair, so its head, chest and arms are nudged by slow,
## smooth drifts whose periods have nothing to do with the clip's length (sums of sines with unrelated periods), and the pattern never lines up with the loop.
## `amount` scales everything (0 = off); `active` (SkeletonModifier3D's own) switches it. It adds to whatever the clip plays, on top of the skeleton's global pose (chest first, then what hangs from it).

const TWO_PI := TAU
## role -> [pitch, yaw, roll] degrees at amount 1 (the largest swing of the sum of drifts)
const BONES := {
	"Spine2": [1.4, 2.2, 1.3],
	"Neck": [1.0, 1.6, 0.9],
	"Head": [1.6, 2.4, 1.4],
	"LeftArm": [4.0, 2.0, 3.0],
	"RightArm": [4.0, 2.0, 3.0],
	"LeftForeArm": [3.0, 1.5, 1.5],
	"RightForeArm": [3.0, 1.5, 1.5],
}
const ORDER := ["Spine2", "Neck", "Head", "LeftArm", "RightArm", "LeftForeArm", "RightForeArm"]

var amount := 1.0
var _bones := {}
var _time := 0.0
var _phases := {}
var _periods := {}


func setup(roles: Dictionary) -> void:
	var skel := get_skeleton()
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	for role: String in ORDER:
		var bone := skel.find_bone(roles.get(role, ""))
		if bone < 0:
			continue
		_bones[role] = bone
		# three unrelated periods (seconds) and phases per channel and bone
		var periods: Array = []
		var phases: Array = []
		for channel in 9: # pitch, yaw, roll x 3 drifts
			periods.append(rng.randf_range(2.1, 9.7))
			phases.append(rng.randf() * TWO_PI)
		_periods[role] = periods
		_phases[role] = phases


func _drift(role: String, channel: int) -> float:
	var periods: Array = _periods[role]
	var phases: Array = _phases[role]
	var sum := 0.0
	for k in 3:
		sum += sin(TWO_PI * _time / float(periods[channel * 3 + k]) + float(phases[channel * 3 + k]))
	return sum / 3.0 * 1.6 # (the mean of three unit sines rarely passes 0.6: scaled so the swing is about the listed angle)


func _process_modification_with_delta(delta: float) -> void:
	_time += delta
	if amount <= 0.0:
		return
	var skel := get_skeleton()
	for role: String in ORDER:
		if not _bones.has(role):
			continue
		var limits: Array = BONES[role]
		var euler := Vector3(_drift(role, 0) * float(limits[0]), _drift(role, 1) * float(limits[1]), _drift(role, 2) * float(limits[2]))
		var pose := skel.get_bone_global_pose(int(_bones[role]))
		pose.basis = Basis.from_euler(euler * amount * (PI / 180.0)) * pose.basis
		skel.set_bone_global_pose(int(_bones[role]), pose)

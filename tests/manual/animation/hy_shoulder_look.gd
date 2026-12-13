extends SkeletonModifier3D
## Sample the generated turn independently of the idle player's breath clock.
## Only headings are transferred. The idle keeps its footing, breathing and arm pose.
const SOURCE := "res://assets/animation/gvhmr_pack/json/HY_Look_Over_Shoulder_v2.json"
var playing := false
var _elapsed := 0.0
var _fps := 30.0
var _angles := PackedVector2Array()
var _turn := Vector2.ZERO
var _bones: Array[int] = []


func setup(roles: Dictionary) -> void:
	for role: String in ["Spine", "Spine1", "Spine2", "Neck", "Head"]:
		_bones.append(get_skeleton().find_bone(roles.get(role, "")))
	var clip := SmplxJsonSource.load_clip(SOURCE)
	var source: Skeleton3D = clip.skeleton
	var anim: Animation = clip.animation
	_fps = clip.fps
	var tracks: Array[int] = []
	# Measure relative to the pelvis. The source pivots both feet during the look.
	for joint: String in ["spine1", "spine2", "spine3", "neck", "head"]:
		tracks.append(anim.find_track(NodePath("Skeleton3D:" + joint), Animation.TYPE_ROTATION_3D))
	source.free()
	var raw := PackedVector2Array()
	for i in anim.track_get_key_count(tracks[0]):
		var rotation := Quaternion.IDENTITY
		var pair := Vector2.ZERO
		for j in tracks.size():
			rotation = rotation * (anim.track_get_key_value(tracks[j], i) as Quaternion)
			var forward := rotation * Vector3.BACK
			if j == 2:
				pair.x = atan2(forward.x, forward.z)
			if j == 4:
				pair.y = atan2(forward.x, forward.z)
		raw.append(pair)
	for i in raw.size():
		var mean := Vector2.ZERO
		for offset in range(-3, 4):
			mean += raw[clampi(i + offset, 0, raw.size() - 1)]
		_angles.append(mean / 7.0 - raw[0])


func start() -> void:
	stop()
	playing = true


func stop() -> void:
	playing = false
	_elapsed = 0.0
	_turn = Vector2.ZERO


func sample(delta: float, strength: float) -> void:
	if not playing:
		return
	_elapsed += delta
	var frame := _elapsed * _fps
	var end := _angles.size() - 1
	if frame >= end:
		stop()
		return
	var i := floori(frame)
	var fade := smoothstep(0.0, 0.55, minf(_elapsed, (end - frame) / _fps))
	_turn = _angles[i].lerp(_angles[i + 1], frame - i) * fade * strength / 100.0


func _process_modification_with_delta(_delta: float) -> void:
	if not playing or _turn.is_zero_approx():
		return
	var skel := get_skeleton()
	var torso := _turn.x
	var look := _turn.y - torso
	var angles := [torso * 0.25, torso * 0.35, torso * 0.4, look * 0.45, look * 0.55]
	var poses: Array[Transform3D] = []
	for bone in _bones:
		if bone >= 0:
			poses.append(skel.get_bone_global_pose(bone))
		else:
			poses.append(Transform3D.IDENTITY)
	var total := 0.0
	for i in _bones.size():
		total += angles[i]
		if _bones[i] >= 0:
			var pose := skel.get_bone_global_pose(_bones[i])
			pose.basis = Basis(Vector3.UP, total) * poses[i].basis
			skel.set_bone_global_pose(_bones[i], pose)


func readout() -> String:
	if not playing:
		return "Shoulder look   Ready"
	return "Look   %.1f s    Torso %.0f°    Head %.0f°" % [
			_elapsed, rad_to_deg(_turn.x), rad_to_deg(_turn.y)]

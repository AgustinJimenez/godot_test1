extends PanelContainer
## Reel-only joint tweaks for the clip on screen: pick a joint, then lift it, turn it out and twist it by some degrees on every frame of the clip
## (a clip with the arms a little low, a head that looks down...). The angles are body-relative, so the same numbers mean the same thing on both
## sides: Lift = the limb's end swings forward (+) or back (-), Out = away from the body (+) or across it (-), Twist = about the bone itself.
## Spine, neck and head: Lift = lean forward, Out = lean to the left, Twist = turn to the left.
## The numbers are kept per clip in assets/animation/gvhmr_pack/tweaks.json (they survive a restart) and are applied to the clip in the library
## from a pristine copy each time, so a slider never piles one edit on another.

signal changed
signal variation_changed(on: bool, amount: float)

const STORE := "res://assets/animation/gvhmr_pack/tweaks.json"
const JOINTS := ["Hips", "Spine", "Spine1", "Spine2", "Neck", "Head", "Shoulder", "Arm", "ForeArm", "Hand", "HandThumb1", "HandThumb2", "UpLeg", "Leg", "Foot"] ## (HandThumb1 / 2: the thumb's base and middle joints; the clip needs a hand preset's thumb track)
const SIDED := ["Shoulder", "Arm", "ForeArm", "Hand", "HandThumb1", "HandThumb2", "UpLeg", "Leg", "Foot"]
const SIDES := ["Both", "Left", "Right"]

var _skeleton: Skeleton3D
var _map: Dictionary
var _player: AnimationPlayer
var _library: AnimationLibrary
var _clip := ""
var _tweaks := {} ## clip -> {role -> [lift, out, twist] degrees}
var _pristine := {} ## clip -> {"object": the library clip last tweaked, "copy": its untouched duplicate}
var _joint: OptionButton
var _side: OptionButton
var _sliders: Array[HSlider] = []
var _labels: Array[Label] = []
var _summary: Label
var _loading := false


func setup(skeleton: Skeleton3D, map: Dictionary, player: AnimationPlayer, library: AnimationLibrary, style: StyleBoxFlat) -> void:
	_skeleton = skeleton
	_map = map
	_player = player
	_library = library
	add_theme_stylebox_override("panel", style)
	custom_minimum_size.x = 380
	var rows := VBoxContainer.new()
	rows.add_theme_constant_override("separation", 6)
	add_child(rows)
	var header := HBoxContainer.new()
	rows.add_child(header)
	var title := Label.new()
	title.text = "Tweak joints"
	title.add_theme_color_override("font_color", Color("e4cf9c"))
	title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	header.add_child(title)
	var reset_joint := Button.new()
	reset_joint.text = "Reset joint"
	reset_joint.pressed.connect(_reset_joint)
	header.add_child(reset_joint)
	var reset_clip := Button.new()
	reset_clip.text = "Reset clip"
	reset_clip.pressed.connect(_reset_clip)
	header.add_child(reset_clip)
	var pick := HBoxContainer.new()
	rows.add_child(pick)
	_joint = OptionButton.new()
	_joint.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	for joint: String in JOINTS:
		_joint.add_item(joint)
	_joint.select(JOINTS.find("Arm"))
	_joint.item_selected.connect(func(_i: int) -> void: _show_joint())
	pick.add_child(_joint)
	_side = OptionButton.new()
	for side: String in SIDES:
		_side.add_item(side)
	_side.item_selected.connect(func(_i: int) -> void: _show_joint())
	pick.add_child(_side)
	for caption: String in ["Lift", "Out", "Twist"]:
		var row := HBoxContainer.new()
		rows.add_child(row)
		var label := Label.new()
		label.text = caption
		label.custom_minimum_size.x = 60
		row.add_child(label)
		var slider := HSlider.new()
		slider.min_value = -90.0 if caption == "Twist" else -60.0
		slider.max_value = 90.0 if caption == "Twist" else 60.0
		slider.step = 0.5
		slider.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		slider.scrollable = false
		slider.value_changed.connect(_edited)
		row.add_child(slider)
		var value := Label.new()
		value.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
		value.custom_minimum_size.x = 64
		row.add_child(value)
		_sliders.append(slider)
		_labels.append(value)
	var variation := HBoxContainer.new()
	rows.add_child(variation)
	var variation_on := CheckBox.new()
	variation_on.text = "Gait variation"
	variation_on.button_pressed = true
	variation.add_child(variation_on)
	var variation_amount := HSlider.new()
	variation_amount.min_value = 0.0
	variation_amount.max_value = 3.0
	variation_amount.step = 0.1
	variation_amount.value = 1.0
	variation_amount.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	variation_amount.scrollable = false
	variation.add_child(variation_amount)
	var variation_label := Label.new()
	variation_label.text = "x1.0"
	variation_label.custom_minimum_size.x = 48
	variation.add_child(variation_label)
	variation_on.toggled.connect(func(on: bool) -> void: variation_changed.emit(on, variation_amount.value))
	variation_amount.value_changed.connect(func(v: float) -> void:
		variation_label.text = "x%.1f" % v
		variation_changed.emit(variation_on.button_pressed, v))
	_summary = Label.new()
	_summary.add_theme_font_size_override("font_size", 13)
	_summary.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	rows.add_child(_summary)
	_load_store()
	_show_joint()


## The clip on screen (its saved tweaks fill the sliders).
func set_clip(clip_name: String) -> void:
	_clip = clip_name
	_show_joint()


func _roles() -> Array[String]:
	var joint: String = JOINTS[_joint.selected]
	var out: Array[String] = []
	if joint in SIDED:
		if _side.selected != 2:
			out.append("Left" + joint)
		if _side.selected != 1:
			out.append("Right" + joint)
	else:
		out.append(joint)
	return out


func _show_joint() -> void:
	_side.disabled = not (JOINTS[_joint.selected] in SIDED)
	var roles := _roles()
	var values: Array = (_tweaks.get(_clip, {}) as Dictionary).get(roles[0], [0.0, 0.0, 0.0])
	_loading = true
	for i in 3:
		_sliders[i].set_value_no_signal(values[i])
		_labels[i].text = "%.1f deg" % values[i]
	_loading = false
	var parts: PackedStringArray = []
	for role: String in (_tweaks.get(_clip, {}) as Dictionary):
		var v: Array = _tweaks[_clip][role]
		parts.append("%s %.0f/%.0f/%.0f" % [role, v[0], v[1], v[2]])
	_summary.text = "Tweaked (lift/out/twist): " + (", ".join(parts) if not parts.is_empty() else "none")


func _edited(_value: float) -> void:
	if _loading or _clip == "":
		return
	var values := [_sliders[0].value, _sliders[1].value, _sliders[2].value]
	var clip_tweaks: Dictionary = _tweaks.get(_clip, {})
	for role: String in _roles():
		if values == [0.0, 0.0, 0.0]:
			clip_tweaks.erase(role)
		else:
			clip_tweaks[role] = values.duplicate()
	if clip_tweaks.is_empty():
		_tweaks.erase(_clip)
	else:
		_tweaks[_clip] = clip_tweaks
	for i in 3:
		_labels[i].text = "%.1f deg" % values[i]
	_save_store()
	_show_joint()
	changed.emit()


func _reset_joint() -> void:
	for slider in _sliders:
		slider.set_value_no_signal(0.0)
	_edited(0.0)


func _reset_clip() -> void:
	_tweaks.erase(_clip)
	_save_store()
	_show_joint()
	changed.emit()


func _load_store() -> void:
	var path := ProjectSettings.globalize_path(STORE)
	if FileAccess.file_exists(path):
		var data: Variant = JSON.parse_string(FileAccess.get_file_as_string(path))
		if data is Dictionary:
			_tweaks = data


func _save_store() -> void:
	var file := FileAccess.open(ProjectSettings.globalize_path(STORE), FileAccess.WRITE)
	if file != null:
		file.store_string(JSON.stringify(_tweaks, " "))


## Puts the clip's saved tweaks on the library clip (from a pristine copy, so the numbers are always the whole story). Stop the player first.
func apply(clip_name: String) -> void:
	var clip := _library.get_animation(StringName(clip_name))
	if clip == null:
		return
	var entry: Dictionary = _pristine.get(clip_name, {})
	if entry.is_empty() or entry.object != clip:
		_pristine[clip_name] = {"object": clip, "copy": clip.duplicate(true)}
	else:
		var copy: Animation = entry.copy
		for track in clip.get_track_count():
			for key in clip.track_get_key_count(track):
				clip.track_set_key_value(track, key, copy.track_get_key_value(track, key))
	var tweaks: Dictionary = _tweaks.get(clip_name, {})
	if tweaks.is_empty():
		return
	var ordered: Array = []
	for role: String in tweaks:
		if _map.has(role) and _skeleton.find_bone(String(_map[role])) >= 0:
			ordered.append(role)
	ordered.sort_custom(func(a: String, b: String) -> bool: return _skeleton.find_bone(String(_map[a])) < _skeleton.find_bone(String(_map[b])))
	var saved_pose: Array[Transform3D] = []
	for bone in _skeleton.get_bone_count():
		saved_pose.append(_skeleton.get_bone_pose(bone))
	var axes := _axes()
	for role: String in ordered:
		_apply_role(clip, role, tweaks[role], axes)
	for bone in saved_pose.size():
		_skeleton.set_bone_pose(bone, saved_pose[bone])


## The character's own axes in skeleton space: left (toward the left leg), up, forward.
func _axes() -> Dictionary:
	_skeleton.reset_bone_poses()
	var left_hip := _skeleton.get_bone_global_rest(_skeleton.find_bone(String(_map["LeftUpLeg"]))).origin
	var right_hip := _skeleton.get_bone_global_rest(_skeleton.find_bone(String(_map["RightUpLeg"]))).origin
	var left := Vector3(left_hip.x - right_hip.x, 0.0, left_hip.z - right_hip.z).normalized()
	var up := Vector3.UP
	return {"left": left, "up": up, "fwd": left.cross(up).normalized()}


func _apply_role(clip: Animation, role: String, values: Array, axes: Dictionary) -> void:
	var bone := _skeleton.find_bone(String(_map[role]))
	var track := -1
	for t in clip.get_track_count():
		if clip.track_get_type(t) == Animation.TYPE_ROTATION_3D and String(clip.track_get_path(t)).get_slice(":", 1) == _skeleton.get_bone_name(bone):
			track = t
			break
	if track < 0:
		return
	var left: Vector3 = axes.left
	var fwd: Vector3 = axes.fwd
	var up: Vector3 = axes.up
	var children := _skeleton.get_bone_children(bone)
	var limb_local := Vector3.UP
	if not children.is_empty():
		limb_local = _skeleton.get_bone_rest(children[0]).origin.normalized()
	if role.ends_with("Hand"): # (the hand's first child is the thumb: the hand's own axis is the way to the middle finger)
		var middle := _skeleton.find_bone(String(_map.get(role + "Middle1", "")))
		if middle >= 0 and _skeleton.get_bone_parent(middle) == bone:
			limb_local = _skeleton.get_bone_rest(middle).origin.normalized()
	var limb := _skeleton.get_bone_global_rest(bone).basis * limb_local
	var outward := left if role.begins_with("Left") else (-left if role.begins_with("Right") else left)
	var forward_target := fwd if absf(limb.dot(fwd)) < 0.99 else up
	var lift_sign := _toward(left, limb, forward_target)
	var out_sign := _toward(fwd, limb, outward)
	var parent := _skeleton.get_bone_parent(bone)
	var lift := deg_to_rad(float(values[0])) * lift_sign
	var out := deg_to_rad(float(values[1])) * out_sign
	var twist := deg_to_rad(float(values[2]))
	var hips := _skeleton.find_bone(String(_map["Hips"]))
	var hips_rest := _skeleton.get_bone_global_rest(hips).basis.get_rotation_quaternion()
	for key in clip.track_get_key_count(track):
		_pose_at(clip, clip.track_get_key_time(track, key))
		# The axes follow the way the pelvis faces in this frame (a clip may face another way than the rest pose does).
		var facing := _skeleton.get_bone_global_pose(hips).basis.get_rotation_quaternion() * hips_rest.inverse()
		var heading := facing * fwd
		var yaw := Quaternion(up, atan2(heading.x * fwd.z - heading.z * fwd.x, heading.x * fwd.x + heading.z * fwd.z))
		var global_turn := Quaternion(yaw * left, lift) * Quaternion(yaw * fwd, out)
		var parent_q := Quaternion.IDENTITY
		if parent >= 0:
			parent_q = _skeleton.get_bone_global_pose(parent).basis.get_rotation_quaternion()
		var local: Quaternion = clip.track_get_key_value(track, key)
		var moved := parent_q.inverse() * global_turn * parent_q * local
		moved = moved * Quaternion(limb_local, twist)
		clip.track_set_key_value(track, key, moved.normalized())


## +1 when turning `limb` about `axis` by a positive angle moves its tip toward `target`, else -1.
func _toward(axis: Vector3, limb: Vector3, target: Vector3) -> float:
	return 1.0 if (Quaternion(axis, 0.2) * limb).dot(target) > limb.dot(target) else -1.0


## The skeleton posed as the clip is at `time` (rotations and positions of every track).
func _pose_at(clip: Animation, time: float) -> void:
	_skeleton.reset_bone_poses()
	for t in clip.get_track_count():
		var bone := _skeleton.find_bone(String(clip.track_get_path(t)).get_slice(":", 1))
		if bone < 0:
			continue
		match clip.track_get_type(t):
			Animation.TYPE_ROTATION_3D:
				_skeleton.set_bone_pose_rotation(bone, clip.rotation_track_interpolate(t, time))
			Animation.TYPE_POSITION_3D:
				_skeleton.set_bone_pose_position(bone, clip.position_track_interpolate(t, time))

extends Node3D
## A reel of catalog clips on a character, for recording (`--write-movie`) and reviewing: every clip of the catalog with the rating `usable` and a name starting with `prefix` (default HY_), one after the other, each
## with its name on screen. `godot --path . --write-movie reel.avi res://tests/manual/animation/hy_clip_viewer.tscn -- reel=1 [prefix=HY_] [only=A,B] [target=res://...character.json (default: the IK v2 lab's human avatar)] [seconds=2.6]`
## Without `reel=1` it is a viewer instead: a dropdown of every clip of the catalog (any rating, the rating beside the name) with `prefix` (default HY_), the chosen one looping, Prev / Next buttons (or Left / Right), a pause box, an orbit camera (drag with the left or middle mouse button, wheel zooms).

## Viewer: raw=1 prefix=Climb_Ledge opens the original SMPL-X skeleton.
const RawSkeleton = preload("res://tests/manual/animation/hy_raw_skeleton.gd")
const IdlePreview = preload("res://tests/manual/animation/hy_idle_preview.gd")
const IdleControls = preload("res://tests/manual/animation/hy_idle_controls.gd")
const WalkPreview = preload("res://tests/manual/animation/hy_walk_preview.gd")
const ProceduralWalk = preload("res://tests/manual/animation/hy_procedural_walk.gd")
const ClipTweaks = preload("res://tests/manual/animation/hy_clip_tweaks.gd")
const GaitVariation = preload("res://tests/manual/animation/hy_gait_variation.gd")
var _procedural: ProceduralWalk ## the panel of the gait shown now (or the first)
var _gaits: Array[ProceduralWalk] = []
var _tweaks: ClipTweaks
var _gait_variation: GaitVariation
var _gait_variation_on := true
var _walk: WalkPreview
var _walk_controls: IdleControls
const HeadSway = preload("res://tests/manual/animation/hy_head_sway.gd")
const ArmSwing = preload("res://tests/manual/animation/hy_arm_swing.gd")
const ShoulderLook = preload("res://tests/manual/animation/hy_shoulder_look.gd")
var _look: ShoulderLook
var _arm_swing: ArmSwing
var _head_sway: HeadSway
var _tuning: IdleControls
var _idle_preview: IdlePreview
var _variation: CheckBox
var _variation_info: Label
var _raw: RawSkeleton
var _character: Node3D
var _clips: Array[String] = []
var _index := -1
var _time := 0.0
var _seconds := 2.6
var _player: AnimationPlayer
var _skeleton: Skeleton3D
var _label: Label
var _camera: Camera3D
var _focus := Vector3(0.0, 1.0, 0.0)
var _viewer := false
var _shot_views: Array[Vector2] = [] ## `views=yaw:pitch,yaw:pitch,...` with `shotdir`: ONE clip, the pose frozen at 1 s, a picture from each view (degrees)
var _view_frame := 0
var _shot_dir := "" ## `shotdir=<folder> only=A,B`: the viewer plays each named clip and saves the window at 0.4 s, 1.0 s and 1.6 s (png), then quits
var _shot_clips: Array[String] = []
var _shot_time := 0.0
var _shot_taken := 0
var _yaw := 0.6 ## the viewer's orbit camera (opens in front of the character, who faces +z): drag with the left or middle mouse button, wheel to zoom
var _pitch := 0.15
var _spin := 0.0 ## `spin=<deg/s>`: the camera turns around the character by itself
var _distance := 1.62
var _entries: Dictionary = {} # name -> catalog entry (the viewer retargets a clip when it is picked)
var _manifest: Dictionary
var _library: AnimationLibrary
var _picker: OptionButton
var _source_picker: OptionButton ## Procedural / Imported
var _category_picker: OptionButton
var _subgroup_picker: OptionButton
var _prompt: Label
var _categories: Dictionary = {} # category -> [clip names]
var _shown: Array[String] = [] # the clips in the chosen category (the dropdown's items)
var _pause: CheckBox
const IK_STUB := preload("res://tests/manual/animation/hy_ik_stub.gd")
var _ik_host: CharacterBody3D ## the IK's host (viewer only): the character hangs under it
var _ik_stub: Node3D
var _floor_mesh: MeshInstance3D
var _ik_mod: Node ## FootIKV2Modifier, off unless `ik=1` or the Foot IK box
var _ik_speeds: Dictionary = {}
var _knee_stats: Dictionary = {}
var _knee_time := 0.0
var _knees := false
var _knee_trace := false
var _ankleh := -1.0 ## `ankleh=0.06`: the IK's planted ankle height (default: from the shoe mesh)
var _scrub: HSlider ## the clip's timeline: follows the playing clip, drag it to scrub (playback holds while dragging)
var _scrub_label: Label
var _scrubbing := false
var _speed := 1.0 ## playback speed (the speed slider): 1.0 is the clip's own
var _scrub_updating := false
var _marks: Array = [] # [clip name, start second] for the sheet maker


func _ready() -> void:
	var options := {}
	for arg in OS.get_cmdline_user_args():
		if "=" in arg:
			options[arg.get_slice("=", 0)] = arg.substr(arg.find("=") + 1) # (everything after the first "=": a value may hold one itself)
	_knees = String(options.get("knees", "0")) != "0"
	_knee_trace = String(options.get("knees", "0")) == "2"
	_ankleh = float(options.get("ankleh", "-1"))
	_seconds = float(options.get("seconds", "2.6"))
	_viewer = not options.has("reel") and not options.has("report")
	_shot_dir = String(options.get("shotdir", ""))
	for key: String in ["collar_limit"]:
		if options.has(key):
			_experiment[key] = float(options[key])
	_yaw = float(options.get("yaw", "0.6")) * PI / 180.0 if options.has("yaw") else _yaw
	_distance = float(options.get("dist", str(_distance)))
	_spin = float(options.get("spin", "0"))
	_pitch = float(options.get("pitch", "8.6")) * PI / 180.0 if options.has("pitch") else _pitch
	_shot_clips.assign(String(options.get("only", "")).split(",", false))
	for view: String in String(options.get("views", "")).split(",", false):
		var parts := view.split(":")
		_shot_views.append(Vector2(float(parts[0]), float(parts[1]) if parts.size() > 1 else 0.0))
	var manifest: Dictionary
	var root: Node
	if options.has("target"): # a character json (the reel's old Y Bot)
		manifest = JSON.parse_string(FileAccess.get_file_as_string(String(options["target"])))
		root = (load(manifest["model_path"]) as PackedScene).instantiate()
		add_child(root)
		_skeleton = root.find_child("Skeleton3D", true, false) as Skeleton3D
	else: # the foot IK v2 lab's character: the male human avatar with the villager clothes
		root = HumanAvatar.build({"gender": "male", "clothes": "villager"}, 1, false)
		if _viewer:
			_ik_attach(root)
		else:
			add_child(root)
		_skeleton = root.find_child("Skeleton3D", true, false) as Skeleton3D
		if options.has("bare"): # only the body mesh: is the pose deformed, or the garment over it?
			for mesh: Node in root.find_children("*", "MeshInstance3D", true, false):
				(mesh as MeshInstance3D).visible = String(mesh.name).ends_with("body")
		var prefix_found = HumanoidRetargeter.detect_bone_prefix(_skeleton)
		manifest = {"humanoid_map": CharacterEditorRigHandler.auto_map(_skeleton) if prefix_found == null or prefix_found == "B-" else CharacterEditorRigHandler.full_map_from_prefix(_skeleton, prefix_found)}
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-45.0, 30.0, 0.0)
	add_child(light)
	var floor_mesh := MeshInstance3D.new()
	_floor_mesh = floor_mesh
	var plane := PlaneMesh.new()
	plane.size = Vector2(40.0, 40.0)
	floor_mesh.mesh = plane
	add_child(floor_mesh)
	_camera = Camera3D.new()
	add_child(_camera)
	_camera.make_current()
	var layer := CanvasLayer.new()
	_label = Label.new()
	_label.position = Vector2(20.0, 20.0)
	_label.add_theme_font_size_override("font_size", 34)
	layer.add_child(_label)
	add_child(layer)
	_player = AnimationPlayer.new()
	root.add_child(_player)
	_player.root_node = _player.get_path_to(_skeleton.get_parent()) # (the clips' tracks are "Skeleton3D:bone": relative to the skeleton's parent)
	var library := AnimationLibrary.new()
	_library = library
	_manifest = manifest
	var prefix := String(options.get("prefix", "" if _viewer else "HY_"))
	var only: PackedStringArray = String(options.get("only", "")).split(",", false)
	for entry: Dictionary in GvhmrPack.catalog():
		var name := String(entry["name"])
		if _viewer:
			if name.begins_with(prefix):
				_entries[name] = entry
				_clips.append(name)
			continue
		if not name.begins_with(prefix) or (only.size() > 0 and not only.has(name)) or (only.size() == 0 and String(entry["rating"]) != "usable"):
			continue
		var clip := GvhmrPack.retarget(GvhmrPack.source_path(entry), _skeleton, manifest["humanoid_map"], GvhmrPack.options_of(entry))
		library.add_animation(StringName(name), clip)
		if options.has("report"): # the hips' height along the clip, and how far the end is from the start (a loop pops by that much)
			for track in clip.get_track_count():
				if clip.track_get_type(track) == Animation.TYPE_POSITION_3D:
					var lo := 1e9
					var hi := -1e9
					for k in clip.track_get_key_count(track):
						var y := (clip.track_get_key_value(track, k) as Vector3).y
						lo = minf(lo, y)
						hi = maxf(hi, y)
					var first := (clip.track_get_key_value(track, 0) as Vector3).y
					var last := (clip.track_get_key_value(track, clip.track_get_key_count(track) - 1) as Vector3).y
					print("REPORT %s hips y %.2f..%.2f, first %.2f, last %.2f, loop pop %.2f m" % [name, lo, hi, first, last, absf(last - first)])
					break
		_clips.append(name)
	for extra in String(options.get("extra", "")).split(";", false): # `extra=Name=path.json;Name2=path2.json`: motion jsons outside the pack (a reference run through GVHMR), listed under Imported, in place
		var pair := extra.split("=", true, 1)
		if pair.size() == 2 and _viewer:
			_entries[pair[0]] = {"name": pair[0], "category": "Crouch", "rating": "reference", "in_place": true, "hands": "relaxed", "loop": false, "json_path": pair[1]}
			_clips.append(pair[0])
	if _viewer: # converted clips: every json of CONVERTED_DIR/<Category>/ is listed under Imported > <Category> (tools/gvhmr/video_to_json.py makes them from a video)
		var root_dir := String(options.get("converted", CONVERTED_DIR))
		for category in DirAccess.get_directories_at(root_dir):
			for file in DirAccess.get_files_at(root_dir.path_join(category)):
				if file.get_extension() != "json" or file.ends_with("_contacts.json"):
					continue
				var clip_name := file.get_basename()
				if _entries.has(clip_name):
					continue
				var idle := clip_name.to_lower().begins_with("idle")
				_entries[clip_name] = {"name": clip_name, "category": category, "rating": "converted", "in_place": String(options.get("inplace", "1")) != "0", "hands": String(options.get("hands", "relaxed_thumb" if category.begins_with("Kimodo") else "relaxed")), "loop": String(options.get("loop", "1")) != "0", "straighten_legs": String(options.get("legs", "1")) != "0" and not category.begins_with("Kimodo"), "stance_trim": float(options.get("trim", 3.0)), "json_path": root_dir.path_join(category).path_join(file),
						"prompt": "A video made by H3 and turned into motion by GVHMR (%s). Shown in place and looped%s." % [category, "" if idle else "; the walk's travel is removed"]}
				_clips.append(clip_name)
	_player.add_animation_library(&"", library)
	if _viewer: # reel-only: the walk and the jog generated from gait profiles fitted to a source clip each
		for gait: Dictionary in ProceduralWalk.GAITS:
			if _entries.has(gait.reference):
				_entries[gait.name] = {"name": gait.name, "category": _entries[gait.reference].get("category", "Walk"), "rating": "reel-only", "hands": gait.hands, "prompt": "Generated natively from a gait profile fitted to %s (no source clip is played). Cadence and step width are parameters." % gait.reference}
				_clips.append(gait.name)
	if _viewer:
		_character = root as Node3D
		var clearance_node := _skeleton.get_node_or_null("ArmClearance") # (`armclear=0` plays the clips without the character's arm clearance)
		if clearance_node != null and String(options.get("armclear", "1")) == "0":
			clearance_node.active = false
		if clearance_node != null: # (tuning from the command line: armbody= and armarm= scale the capsules' and the points' radii, armmargin= is in metres)
			clearance_node.body_scale = float(options.get("armbody", clearance_node.body_scale))
			clearance_node.arm_scale = float(options.get("armarm", clearance_node.arm_scale))
			clearance_node.clearance = float(options.get("armmargin", clearance_node.clearance))
			clearance_node.attack_rate = float(options.get("attack", clearance_node.attack_rate))
			clearance_node.thumb_radius = float(options.get("thumbr", clearance_node.thumb_radius))
			clearance_node.thumb_omega = float(options.get("thumbomega", clearance_node.thumb_omega))
			clearance_node.thumb_attack_rate = float(options.get("thumbattack", clearance_node.thumb_attack_rate))
			clearance_node.thumb_release_rate = float(options.get("thumbrelease", clearance_node.thumb_release_rate))
			clearance_node.max_thumb_deg = float(options.get("thumbmax", clearance_node.max_thumb_deg))
			clearance_node.release_rate = float(options.get("release", clearance_node.release_rate))
		if _ik_host != null:
			_ik_install(manifest, String(options.get("ik", "0")) == "1")
		_raw = RawSkeleton.new()
		_raw.visible = options.get("raw", "0") == "1"
		_character.visible = not _raw.visible
		add_child(_raw)
		_build_viewer(layer)
		if String(options.get("meshclip", "")) != "": # `meshclip=Name` (with `only=Name`): how far the hands get into the real skinned leg meshes (trousers and body), frame by frame, then quit
			_mesh_clip_report(String(options["meshclip"]))
			return
		if String(options.get("measure", "")) != "": # `measure=A,B` (with `only=A,B`): numbers for the feet and the snaps of each clip, then quit
			_measure_clips(String(options["measure"]).split(",", false))
			return
		var wanted := String(options.get("clip", DEFAULT_CLIP)) # (`clip=Name` opens on that clip)
		var initial: String = wanted if _entries.has(wanted) else String(ProceduralWalk.GAITS[0].name) # (for now: the imported idle of 15 dec, legs straightened)
		if _shot_dir != "" and not _shot_clips.is_empty():
			initial = _shot_clips[0]
		if _entries.has(initial):
			_select_clip(initial)
		elif _source_picker.item_count > 0:
			_fill_source(0)
		return
	_next()


## The json a clip is retargeted from: the pack's, or the path an `extra=` entry carries.
func _source_json(entry: Dictionary) -> String:
	return String(entry["json_path"]) if entry.has("json_path") else GvhmrPack.source_path(entry)


## Hands against the REAL skinned meshes (not the capsules): for every 3rd frame the vertices of each piece that covers the legs are skinned with the current pose, and for the hands' points
## (wrist, hand middle, knuckle, fingertip) the nearest vertex and its normal give a signed gap (+ outside the surface, - inside). Prints the worst frames, then quits.
func _mesh_clip_report(name: String) -> void:
	_pick(_clips.find(name))
	_player.speed_scale = 0.0
	var skeleton := _skeleton
	var leg_bones := PackedStringArray(["mixamorig_Hips", "mixamorig_LeftUpLeg", "mixamorig_RightUpLeg", "mixamorig_LeftLeg", "mixamorig_RightLeg", "mixamorig_Spine"])
	var pieces: Array = []
	for m: MeshInstance3D in _character.find_children("*", "MeshInstance3D", true, false):
		if m.mesh == null or m.skin == null or m.mesh.get_surface_count() == 0 or String(m.name) in ["Eyes", "Brows", "Lashes"]:
			continue
		var arrays := m.mesh.surface_get_arrays(0)
		var verts: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		var normals: PackedVector3Array = arrays[Mesh.ARRAY_NORMAL]
		var bones: PackedInt32Array = arrays[Mesh.ARRAY_BONES]
		var weights: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS]
		var leg_bind := {}
		for i in m.skin.get_bind_count():
			if m.skin.get_bind_name(i) in leg_bones:
				leg_bind[i] = true
		var region := PackedInt32Array()
		for v in verts.size():
			var w := 0.0
			for k in 4:
				if leg_bind.has(bones[v * 4 + k]):
					w += weights[v * 4 + k]
			if w > 0.5:
				region.append(v)
		if region.size() > 400:
			pieces.append({"node": m, "verts": verts, "normals": normals, "bones": bones, "weights": weights, "region": region})
	var report := []
	var duration := _player.current_animation_length
	var t := 0.0
	while t < duration:
		_player.seek(t, true)
		await skeleton.skeleton_updated
		if t < 0.1: # (the first frames: the arm clearance has no history yet and the pose is not settled; they are played, not reported)
			t += 1.0 / 60.0
			continue
		var probes := {}
		for side in ["Left", "Right"]:
			var wrist := skeleton.get_bone_global_pose(skeleton.find_bone("mixamorig_%sHand" % side)).origin
			var knuckle := skeleton.get_bone_global_pose(skeleton.find_bone("mixamorig_%sHandMiddle1" % side)).origin
			probes[side + " wrist"] = wrist
			probes[side + " hand middle"] = (wrist + knuckle) * 0.5
			for finger in ["Thumb", "Index", "Middle", "Ring", "Pinky"]: # (the real end bone of each finger, curled or not)
				var tip_bone := skeleton.find_bone("mixamorig_%sHand%s4" % [side, finger])
				if tip_bone < 0:
					tip_bone = skeleton.find_bone("mixamorig_%sHand%s3" % [side, finger]) # (a rig whose fingers stop at three bones, as the native clearance falls back to)
				if tip_bone >= 0:
					probes["%s %s tip" % [side, finger.to_lower()]] = skeleton.get_bone_global_pose(tip_bone).origin
		for piece: Dictionary in pieces:
			var m: MeshInstance3D = piece["node"]
			var binds: Array = []
			for i in m.skin.get_bind_count():
				var bone_index := m.skin.get_bind_bone(i)
				if bone_index < 0: # (the skin binds by name)
					bone_index = skeleton.find_bone(m.skin.get_bind_name(i))
				binds.append(skeleton.get_bone_global_pose(bone_index) * m.skin.get_bind_pose(i))
			var best := {}
			for key: String in probes:
				best[key] = [1e9, 0.0]
			for v: int in piece["region"]:
				var pos := Vector3.ZERO
				var nrm := Vector3.ZERO
				for k in 4:
					var w: float = piece["weights"][v * 4 + k]
					if w <= 0.0:
						continue
					var tr: Transform3D = binds[piece["bones"][v * 4 + k]]
					pos += (tr * piece["verts"][v]) * w
					nrm += (tr.basis * piece["normals"][v]) * w
				nrm = nrm.normalized()
				for key: String in probes:
					var d: float = pos.distance_to(probes[key])
					if d < best[key][0]:
						best[key] = [d, (probes[key] - pos).dot(nrm)]
			for key: String in probes:
				if best[key][0] < 0.12:
					report.append({"t": t, "piece": String(m.name), "probe": key, "dist": best[key][0], "gap": best[key][1]})
		t += 1.0 / 60.0 # (consecutive frames, like playing: the arm clearance eases from one pose to the next, so a coarser step would measure its lag, not the clip)
	var by_piece := {}
	for r: Dictionary in report:
		var k: String = "%s | %s" % [r["piece"], r["probe"]]
		if not by_piece.has(k) or r["gap"] < by_piece[k]["gap"]:
			by_piece[k] = r
	print("MESHCLIP %s: worst signed gap per piece and point (negative = the point is inside that mesh), clip of %.1f s" % [name, duration])
	var keys: Array = by_piece.keys()
	keys.sort_custom(func(a, b): return by_piece[a]["gap"] < by_piece[b]["gap"])
	for k: String in keys.slice(0, 14):
		var r: Dictionary = by_piece[k]
		print("MESHCLIP   %-34s gap %+.1f cm at %.1f s (nearest vertex %.1f cm)" % [k, r["gap"] * 100.0, r["t"], r["dist"] * 100.0])
	get_tree().quit()


const ClipMeasure = preload("res://tests/manual/animation/hy_clip_measure.gd")


func _measure_clips(names: PackedStringArray) -> void:
	for name in names:
		if not _clips.has(name):
			print("CLIPCHECK %s: not in the library" % name)
			continue
		_pick(_clips.find(name)) # (retargets it the first time)
		var clearance := _skeleton.get_node_or_null("ArmClearance")
		if clearance != null:
			clearance.reset_peak()
		if OS.get_cmdline_user_args().has("handplay"):
			await ClipMeasure.hand_play(get_tree(), _player, _skeleton, name)
			continue
		var result: Dictionary = await ClipMeasure.run(get_tree(), _player, _skeleton, name)
		ClipMeasure.report(result)
		if clearance != null:
			print("ARMCLEAR %s: deepest point inside the body %.1f cm, still inside after the correction %.1f cm, biggest correction %.1f deg" % [name, clearance.get_peak_push() * 100.0, clearance.get_peak_residual() * 100.0, clearance.get_peak_correction_deg()])
	get_tree().quit()


## The first dropdown is the source: "Procedural" (ProceduralWalk.GAITS: made by the native generator, no clip played) or "Imported" (every clip of the catalog, listed by category).
const PROCEDURAL_CATEGORY := "Procedural"
## The clip the viewer opens on (when it exists in the library; else the first procedural one).
const DEFAULT_CLIP := "Idle_Stand_00"
## Where converted videos live: one folder per category (the folder name is the category shown under Imported).
const CONVERTED_DIR := "E:/repo/gvhmr_work/converted"
## Clips listed beside the procedural ones to compare against: HY-Motion (same prompt style as HY_Walk_Masculine_v2) and an H3 video turned into motion by GVHMR.
## (the procedural session: the generated clips and pack clips are commented out, so the lists show only the procedural animations; put one back to compare against it)
const COMPARE_CLIPS := [
	#"HY_Jog_Masculine_v2",
	#"Run_Jog_Casual_H3",
	#"Run_Sprint_Casual_H3",
	#"Crouch_Idle_Tactical_H3",
	#"Crouch_LookAround_Tactical_H3",
	#"Crouch_Idle_Kneel_H3",
]

const GROUPS: Array = [["Beam", "Beam"], ["Monkey bars", "Bar"], ["Rope", "Rope"], ["Zipline", "Zip"], ["Pole", "Pole"], ["Ladder", "Ladder"], ["Cover", "Cover"], ["Vault", "Vault"], ["Vault", "Mantle"], ["Slide", "Slide"], ["Wall run / jump", "WallRun"], ["Wall run / jump", "WallJump"], ["Wall run / jump", "WallKick"], ["Wall run / jump", "TicTac"],
		["Wall climb", "Wall"], ["Wall climb", "Sidle"], ["Hang / shimmy", "Hang"], ["Hang / shimmy", "Shimmy"], ["Hang / shimmy", "Drop"], ["Hang / shimmy", "Pull"], ["Hang / shimmy", "Ledge"], ["Hang / shimmy", "Corner"], ["Hang / shimmy", "Grab"],
		["Leap / land", "Leap"], ["Leap / land", "Jump"], ["Leap / land", "Land"], ["Leap / land", "Roll"], ["Slip / fall", "Slip"], ["Slip / fall", "Fall"], ["Slip / fall", "Stumble"], ["Crawl / sneak", "Crawl"], ["Crawl / sneak", "Sneak"]]


## The Kimodo source's categories, in the order of the locomotion types (idle, walk, crouch, then the faster gaits, then the rest).
const KIMODO_TYPES := ["Idle", "Walk", "Crouch", "Jog", "Run", "Sprint", "Turn", "Jump / vault / land", "Other"]


## The Kimodo source's subgroups: the direction of the move, in this order.
const KIMODO_DIRECTIONS := ["Forward", "Backward", "Strafe left", "Strafe right", "Curves", "Start / stop", "Other"]


## The direction of a Kimodo clip, from its name ("back" before anything else: Walk_Back_Stop is a backward clip).
func _kimodo_direction(name: String) -> String:
	var n := name.to_lower()
	var type := _kimodo_type(name)
	if n.contains("back"):
		return "Backward"
	if n.contains("strafe"):
		return "Strafe left" if n.contains("left") else ("Strafe right" if n.contains("right") else "Other")
	if n.contains("arc") or n.contains("cut"):
		return "Curves"
	if n.contains("accel") or n.contains("decel") or n.contains("stop"):
		return "Start / stop"
	if ["Walk", "Crouch", "Jog", "Run", "Sprint"].has(type):
		return "Forward"
	return "Other"


## The kind of locomotion of a Kimodo clip, from its name (the first rule that matches: "Accel_Walk_Sprint" is a sprint clip, "Run_Jump" a jump, "StrafeJog_Left" a jog).
func _kimodo_type(name: String) -> String:
	var n := name.to_lower()
	if n.contains("crouch"):
		return "Crouch"
	if n.contains("idle"):
		return "Idle"
	if n.contains("sprint"):
		return "Sprint"
	if n.contains("jump") or n.contains("vault") or n.contains("land"):
		return "Jump / vault / land"
	if n.contains("turn"):
		return "Turn"
	if n.contains("run"):
		return "Run"
	if n.contains("jog"):
		return "Jog"
	if n.contains("walk") or n.contains("strafe"):
		return "Walk"
	return "Other"


## The dropdown's category of a clip: the catalog's own, but its big "Climb" is split by what the clip is for (from its name).
func _category_of(name: String, entry: Dictionary) -> String:
	if _is_procedural(name):
		return PROCEDURAL_CATEGORY
	var category := String(entry.get("category", "Other"))
	if category.begins_with("Kimodo"): # (the Kimodo source: grouped by the kind of locomotion, whatever folder the clip is in)
		return "Kimodo/" + _kimodo_type(name)
	if category == "Run": # (the catalog's Run holds jogs and sprints)
		return "Sprint" if name.to_lower().contains("sprint") else "Run / jog"
	if category != "Climb":
		return category
	var stem := name.trim_prefix("HY_")
	for group: Array in GROUPS:
		if stem.begins_with(String(group[1])) or stem.contains(String(group[1])):
			return "Climb: " + String(group[0])
	return "Climb: other"


## The body, face and underwear (everything that is not a garment): off leaves the clothes alone, to look at them without the body behind.
func _show_body(on: bool) -> void:
	for mi: MeshInstance3D in _skeleton.get_parent().find_children("*", "MeshInstance3D", true, false):
		if not String(mi.name).begins_with("@") and String(mi.name) != "male_underwear":
			mi.visible = on


## The shirt is the garment mesh with the most vertices weighted to the arm bones (its sleeves); the body and the other garments are left alone.
func _show_shirt(on: bool) -> void:
	var map: Dictionary = _manifest["humanoid_map"]
	var arms := {}
	for role: String in ["LeftArm", "LeftForeArm", "LeftHand", "RightArm", "RightForeArm", "RightHand"]:
		arms[_skeleton.find_bone(String(map[role]))] = true
	var shirt: MeshInstance3D = null
	var most := 0
	for mi: MeshInstance3D in _skeleton.get_parent().find_children("*", "MeshInstance3D", true, false):
		if mi.skin == null or mi.mesh == null or String(mi.name).ends_with("body"):
			continue
		var binds: Array[int] = []
		for i in mi.skin.get_bind_count():
			var bone := mi.skin.get_bind_bone(i)
			binds.append(bone if bone >= 0 else _skeleton.find_bone(mi.skin.get_bind_name(i)))
		var arrays := mi.mesh.surface_get_arrays(0)
		var bones: PackedInt32Array = arrays[Mesh.ARRAY_BONES]
		var weights: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS]
		if bones.is_empty():
			continue
		var per := bones.size() / (arrays[Mesh.ARRAY_VERTEX] as PackedVector3Array).size()
		var count := 0
		for v in (arrays[Mesh.ARRAY_VERTEX] as PackedVector3Array).size():
			var share := 0.0
			for k in per:
				if arms.has(binds[bones[v * per + k]]):
					share += weights[v * per + k]
			count += 1 if share >= 0.9 else 0
		if count > most:
			most = count
			shirt = mi
	if shirt != null and most > 200:
		shirt.visible = on
		# The garments under the shirt are drawn pulled in where the shirt covers them (`covered_inset`): with the shirt off that shows as holes and notches at the waistband.
		for mi: MeshInstance3D in _skeleton.get_parent().find_children("*", "MeshInstance3D", true, false):
			var material := mi.material_override as ShaderMaterial
			if mi == shirt or material == null or material.shader == null:
				continue
			var inset: Variant = material.get_shader_parameter(&"covered_inset")
			if inset == null:
				continue
			if not mi.has_meta(&"covered_inset_kept"):
				mi.set_meta(&"covered_inset_kept", inset)
			material.set_shader_parameter(&"covered_inset", mi.get_meta(&"covered_inset_kept") if on else 0.0)


func _is_procedural(name: String) -> bool:
	if COMPARE_CLIPS.has(name):
		return true
	for gait: Dictionary in ProceduralWalk.GAITS:
		if gait.name == name:
			return true
	return false


func _build_viewer(layer: CanvasLayer) -> void:
	for name in _clips:
		var category := _category_of(name, _entries[name])
		if not _categories.has(category):
			_categories[category] = []
		(_categories[category] as Array).append(name)
	_label.position = Vector2(20.0, 70.0)
	_label.add_theme_font_size_override("font_size", 26)
	_label.anchor_right = 0.5
	_label.offset_right = -90.0
	_label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	var bar := HBoxContainer.new()
	bar.position = Vector2(20.0, 16.0)
	layer.add_child(bar)
	if _viewer:
		var timeline := HBoxContainer.new()
		timeline.set_anchors_preset(Control.PRESET_BOTTOM_WIDE)
		timeline.offset_left = 24.0
		timeline.offset_right = -420.0 # (the clip-tweaks panel is 380 px wide at the bottom right, 20 px from the edge)
		timeline.offset_top = -52.0
		timeline.offset_bottom = -20.0
		_scrub_label = Label.new()
		_scrub_label.custom_minimum_size.x = 170.0
		_scrub_label.add_theme_font_size_override("font_size", 20)
		_scrub_label.add_theme_color_override("font_outline_color", Color.BLACK)
		_scrub_label.add_theme_constant_override("outline_size", 5)
		timeline.add_child(_scrub_label)
		_scrub = HSlider.new()
		_scrub.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		_scrub.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		_scrub.min_value = 0.0
		_scrub.max_value = 1.0
		_scrub.step = 0.001
		_scrub.drag_started.connect(func() -> void:
			_scrubbing = true
			_player.speed_scale = 0.0)
		_scrub.drag_ended.connect(func(_changed: bool) -> void:
			_scrubbing = false
			_player.speed_scale = 0.0 if _pause.button_pressed else _speed)
		_scrub.value_changed.connect(func(v: float) -> void:
			if not _scrub_updating and _player != null and _player.current_animation != "":
				_player.seek(v, true))
		timeline.add_child(_scrub)
		var speed_label := Label.new()
		speed_label.custom_minimum_size.x = 118.0
		speed_label.add_theme_font_size_override("font_size", 20)
		speed_label.add_theme_color_override("font_outline_color", Color.BLACK)
		speed_label.add_theme_constant_override("outline_size", 5)
		speed_label.text = "   speed 1.00x"
		timeline.add_child(speed_label)
		var speed_slider := HSlider.new()
		speed_slider.custom_minimum_size.x = 170.0
		speed_slider.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		speed_slider.min_value = 0.05
		speed_slider.max_value = 2.0
		speed_slider.step = 0.05
		speed_slider.value = 1.0
		speed_slider.value_changed.connect(func(v: float) -> void:
			_speed = v
			speed_label.text = "   speed %.2fx" % v
			if _player != null and not _scrubbing and not _pause.button_pressed:
				_player.speed_scale = _speed)
		timeline.add_child(speed_slider)
		var speed_reset := Button.new()
		speed_reset.text = "1x"
		speed_reset.pressed.connect(func() -> void: speed_slider.value = 1.0)
		timeline.add_child(speed_reset)
		layer.add_child(timeline)
	var prev := Button.new()
	prev.text = "<"
	prev.pressed.connect(func() -> void: _step(-1))
	bar.add_child(prev)
	_source_picker = OptionButton.new()
	_source_picker.custom_minimum_size = Vector2(150.0, 0.0)
	var source_counts := {"Procedural": 0, "Imported": 0, "Kimodo": 0}
	for category: String in _categories:
		source_counts[_source_of_category(category)] += (_categories[category] as Array).size()
	for source: Array in [["Procedural", source_counts["Procedural"]], ["Imported", source_counts["Imported"]], ["Kimodo", source_counts["Kimodo"]]]:
		if int(source[1]) > 0:
			_source_picker.add_item("%s (%d)" % [source[0], source[1]])
			_source_picker.set_item_metadata(_source_picker.item_count - 1, source[0])
	_source_picker.item_selected.connect(func(i: int) -> void: _fill_source(i))
	bar.add_child(_source_picker)
	_category_picker = OptionButton.new()
	_category_picker.custom_minimum_size = Vector2(230.0, 0.0)
	_category_picker.item_selected.connect(_fill_category)
	bar.add_child(_category_picker)
	_subgroup_picker = OptionButton.new()
	_subgroup_picker.custom_minimum_size.x = 120.0
	_subgroup_picker.item_selected.connect(_fill_subgroup)
	bar.add_child(_subgroup_picker)
	_picker = OptionButton.new()
	_picker.custom_minimum_size = Vector2(320.0, 0.0)
	_picker.fit_to_longest_item = false
	_picker.item_selected.connect(func(i: int) -> void: _pick(_clips.find(_shown[i])))
	bar.add_child(_picker)
	var next := Button.new()
	next.text = ">"
	next.pressed.connect(func() -> void: _step(1))
	bar.add_child(next)
	_pause = CheckBox.new()
	_pause.text = "pause"
	_pause.toggled.connect(func(on: bool) -> void: _player.speed_scale = 0.0 if on else _speed)
	bar.add_child(_pause)
	var body_toggle := CheckBox.new()
	body_toggle.text = "Body"
	body_toggle.button_pressed = true
	body_toggle.toggled.connect(func(on: bool) -> void: _show_body(on))
	bar.add_child(body_toggle)
	var shirt_toggle := CheckBox.new()
	shirt_toggle.text = "Shirt"
	shirt_toggle.button_pressed = true
	shirt_toggle.toggled.connect(func(on: bool) -> void: _show_shirt(on))
	bar.add_child(shirt_toggle)
	var raw_toggle := CheckBox.new()
	raw_toggle.text = "Raw skeleton"
	raw_toggle.button_pressed = _raw.visible
	raw_toggle.toggled.connect(_toggle_raw)
	bar.add_child(raw_toggle)
	_variation = CheckBox.new()
	_variation.text = "Idle variation"
	_variation.button_pressed = true
	_variation.toggled.connect(_toggle_variation)
	bar.add_child(_variation)
	var clearance_toggle := CheckBox.new() # (the character's own feature, ArmClearance: off to see the clip as it is)
	clearance_toggle.text = "Arm clearance"
	clearance_toggle.button_pressed = true
	clearance_toggle.toggled.connect(func(on: bool) -> void:
		var node := _skeleton.get_node_or_null("ArmClearance")
		if node != null:
			node.active = on)
	bar.add_child(clearance_toggle)
	if _ik_mod != null:
		var ik_toggle := CheckBox.new() # (the game's FootIKV2Modifier on a flat floor: off to see the clip as it is baked)
		ik_toggle.text = "Foot IK"
		ik_toggle.button_pressed = _ik_mod.enabled
		ik_toggle.toggled.connect(_toggle_ik)
		bar.add_child(ik_toggle)
	# Keep long prompts clear of the clip title and the character.
	var panel := PanelContainer.new()
	layer.add_child(panel)
	panel.set_anchors_preset(Control.PRESET_TOP_RIGHT)
	panel.offset_left = -400.0
	panel.offset_right = -20.0
	panel.offset_top = 62.0
	var style := StyleBoxFlat.new()
	style.bg_color = Color(0.06, 0.07, 0.09, 0.85)
	style.set_corner_radius_all(6)
	style.set_content_margin_all(12.0)
	panel.add_theme_stylebox_override("panel", style)
	var details := VBoxContainer.new()
	details.add_theme_constant_override("separation", 12)
	panel.add_child(details)
	_prompt = Label.new()
	_prompt.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	details.add_child(_prompt)
	_variation_info = Label.new()
	_variation_info.add_theme_color_override("font_color", Color("9ce4db"))
	details.add_child(_variation_info)
	_tuning = IdleControls.new()
	layer.add_child(_tuning)
	_tuning.build(style)
	_tuning.edited.connect(_tune_idle)
	_head_sway = HeadSway.new()
	_skeleton.add_child(_head_sway)
	_head_sway.setup(_manifest["humanoid_map"])
	_arm_swing = ArmSwing.new()
	_skeleton.add_child(_arm_swing)
	_arm_swing.setup(_manifest["humanoid_map"])
	_look = ShoulderLook.new()
	_skeleton.add_child(_look)
	_look.setup(_manifest["humanoid_map"])
	_tuning.glance_requested.connect(_play_glance)
	_walk_controls = IdleControls.new()
	layer.add_child(_walk_controls)
	_walk_controls.build(style, WalkPreview.CONTROLS)
	_walk = WalkPreview.new()
	_skeleton.add_child(_walk)
	_walk.setup(_manifest["humanoid_map"], _walk_controls.values)
	_walk_controls.edited.connect(_tune_walk)
	_walk_controls.glance_requested.connect(_walk_glance)
	for gait: Dictionary in ProceduralWalk.GAITS:
		var gait_panel := ProceduralWalk.new()
		layer.add_child(gait_panel)
		gait_panel.setup(_skeleton, _manifest["humanoid_map"], _player, _library, style, gait, _ensure_clip)
		gait_panel.visible = false
		gait_panel.rebuilt.connect(_procedural_changed)
		_gaits.append(gait_panel)
	_procedural = _gaits[0]
	_tweaks = ClipTweaks.new()
	layer.add_child(_tweaks)
	_tweaks.setup(_skeleton, _manifest["humanoid_map"], _player, _library, style)
	_tweaks.set_anchors_preset(Control.PRESET_BOTTOM_RIGHT, false)
	_tweaks.grow_vertical = Control.GROW_DIRECTION_BEGIN
	_tweaks.grow_horizontal = Control.GROW_DIRECTION_BEGIN
	_tweaks.offset_left = -400.0
	_tweaks.offset_right = -20.0
	_tweaks.offset_top = -20.0
	_tweaks.offset_bottom = -20.0
	_tweaks.changed.connect(_tweaks_changed)
	_gait_variation = GaitVariation.new()
	_skeleton.add_child(_gait_variation)
	_gait_variation.setup(_manifest["humanoid_map"])
	_tweaks.variation_changed.connect(func(on: bool, amount: float) -> void:
		_gait_variation_on = on
		_gait_variation.amount = amount
		_gait_variation.active = _gait_variation_on and _gait_variation_wanted(_clips[_index]))


## A switch or a slider of the procedural walk panel: regenerate, and keep the stride phase, the pause and the camera.
func _procedural_changed() -> void:
	var name := _clips[_index]
	var showing_procedural: bool = name == _procedural.clip_name
	var phase := _procedural.phase_of(_player.current_animation_position, showing_procedural)
	var target: String = _procedural.clip_name if _procedural.procedural else _procedural.reference
	_pick(_clips.find(target))
	if _library.has_animation(StringName(target)):
		_player.seek(_procedural.time_of(phase, target == _procedural.clip_name), true)


## The gait variation drifts only the looping run clips the walk / idle variation does not already cover.
func _gait_variation_wanted(name: String) -> bool:
	return not (name in WalkPreview.CLIPS or name in IdlePreview.CLIPS)


## A slider of the joint tweaks: apply them to the clip on screen, keeping its place in the loop.
func _tweaks_changed() -> void:
	var at := _player.current_animation_position
	_pick(_index)
	if _player.current_animation != "":
		_player.seek(at, true)


func _walk_glance() -> void:
	_walk.glance()
	_pause.button_pressed = false


func _tune_walk(key: String) -> void:
	_walk.sample(0.0, key)
	_head_sway.sample(0.0, _walk_controls.values.head_sway)
	if _pause.button_pressed:
		_skeleton.advance(0.0)
	_refresh_variation_info()


func _play_glance() -> void:
	if _idle_preview == null or _look.playing:
		return
	_look.start()
	_tuning.glance_button.disabled = true
	_pause.button_pressed = false


func _tune_idle(key: String) -> void:
	if _idle_preview != null:
		if key not in ["head_sway", "arm_swing", "glance"]:
			_show_duration(_idle_preview.tune(key, _player, _skeleton, _manifest["humanoid_map"]))
		_head_sway.sample(0.0, _tuning.values.head_sway)
		_arm_swing.sample(0.0, _tuning.values.arm_swing)
		_look.sample(0.0, _tuning.values.glance)
		if _pause.button_pressed:
			_skeleton.advance(0.0)
		_refresh_variation_info()


func _toggle_variation(_enabled: bool) -> void:
	var time := _player.current_animation_position
	_pick(_index)
	_player.seek(time, true)


func _toggle_raw(enabled: bool) -> void:
	var time := (_player if enabled else _raw.player).current_animation_position
	_raw.visible = enabled
	_character.visible = not enabled
	_pick(_index)
	var active := _raw.player if enabled else _player
	active.seek(minf(time, active.current_animation_length), true)
	if enabled:
		_raw.update_pose(0.0)


## Version tags are independent of the catalog's quality ratings.
func _subgroup(name: String) -> String:
	if _entries.has(name) and String((_entries[name] as Dictionary).get("category", "")).begins_with("Kimodo"):
		return _kimodo_direction(name)
	return "V2" if name.to_lower().split("_").has("v2") else "Other"


func _select_clip(name: String) -> void:
	var source := _source_of_category(_category_of(name, _entries[name])) if _entries.has(name) else "Imported"
	for i in _source_picker.item_count:
		if _source_picker.get_item_metadata(i) == source:
			_fill_source(i, name)
			return
	_pick(_clips.find(name)) # (a clip that is not in the lists: shown anyway)


## The source a category belongs to: Procedural (the native gaits), Kimodo (the text-to-motion clips: folders named Kimodo...) or Imported (everything else: the pack and the converted videos).
func _source_of_category(category: String) -> String:
	if category == PROCEDURAL_CATEGORY:
		return "Procedural"
	return "Kimodo" if category.begins_with("Kimodo") else "Imported"


## The source (procedural, imported or Kimodo) was chosen: the category dropdown lists its categories (with `initial`'s selected).
func _fill_source(index: int, initial: String = "") -> void:
	_source_picker.select(index)
	var source_name := String(_source_picker.get_item_metadata(index))
	_category_picker.clear()
	var names: Array = _categories.keys()
	names.sort_custom(func(a: String, b: String) -> bool:
		if a.begins_with("Kimodo/") and b.begins_with("Kimodo/"):
			return KIMODO_TYPES.find(a.trim_prefix("Kimodo/")) < KIMODO_TYPES.find(b.trim_prefix("Kimodo/"))
		return a < b)
	var selected := 0
	var wanted := _category_of(initial, _entries[initial]) if initial != "" else ""
	for category: String in names:
		if _source_of_category(category) != source_name:
			continue
		_category_picker.add_item("%s (%d)" % [category.trim_prefix("Kimodo/"), (_categories[category] as Array).size()])
		_category_picker.set_item_metadata(_category_picker.item_count - 1, category)
		if category == wanted:
			selected = _category_picker.item_count - 1
	_fill_category(selected, initial)


func _fill_category(index: int, initial: String = "") -> void:
	_category_picker.select(index)
	var category := String(_category_picker.get_item_metadata(index))
	var names: Array = _categories[category]
	var counts := {"V2": 0, "Other": 0}
	var groups: Array
	if category.begins_with("Kimodo/"): # (the Kimodo source: by direction of the move)
		counts.clear()
		for name: String in names:
			counts[_subgroup(name)] = int(counts.get(_subgroup(name), 0)) + 1
		groups = KIMODO_DIRECTIONS.filter(func(g: String) -> bool: return counts.has(g))
		if groups.size() > 1:
			groups.append("All")
		counts["All"] = names.size()
	else:
		for name: String in names:
			counts[_subgroup(name)] += 1
		groups = ["V2", "Other", "All"] if counts["V2"] > 0 and category != PROCEDURAL_CATEGORY else ["All"]
		counts["All"] = names.size()
	_subgroup_picker.clear()
	var selected := 0
	for group: String in groups:
		if counts.get(group, 0) == 0 or (group == "All" and counts.get("Other", 1) == 0):
			continue
		var item := _subgroup_picker.item_count
		_subgroup_picker.add_item("%s (%d)" % [group, counts[group]])
		_subgroup_picker.set_item_metadata(item, group)
		if initial != "" and _subgroup(initial) == group:
			selected = item
	_subgroup_picker.disabled = _subgroup_picker.item_count == 1
	_subgroup_picker.visible = category != PROCEDURAL_CATEGORY
	_fill_subgroup(selected, initial)


func _fill_subgroup(index: int, initial: String = "") -> void:
	_subgroup_picker.select(index)
	var group := String(_subgroup_picker.get_item_metadata(index))
	var category := String(_category_picker.get_item_metadata(_category_picker.selected))
	_picker.clear()
	_shown.clear()
	for name: String in _categories[category]:
		if group != "All" and _subgroup(name) != group:
			continue
		_shown.append(name)
		_picker.add_item("%s   [%s]" % [name, String((_entries[name] as Dictionary).get("rating", "?"))])
	_pick(_clips.find(initial if _shown.has(initial) else _shown[0]))


## Previous / next stays inside the filtered animation list.
func _step(by: int) -> void:
	if _shown.size() < 2:
		return
	var at := _shown.find(_clips[_index])
	_pick(_clips.find(_shown[posmod(at + by, _shown.size())]))


## The viewer plays clip `i` on a loop (it is retargeted the first time it is picked).
func _pick(i: int) -> void:
	_index = i
	var name := _clips[i]
	var entry: Dictionary = _entries[name]
	if _shown.has(name):
		_picker.select(_shown.find(name))
	var prompt := String(entry.get("prompt", "")).strip_edges()
	_prompt.text = "Prompt\n" + prompt if not prompt.is_empty() else "No prompt saved"
	_idle_preview = null
	_variation_info.hide()
	var walking := name in WalkPreview.CLIPS
	var pair := false
	for gait_panel in _gaits:
		gait_panel.visible = false
		if name == gait_panel.clip_name or name == gait_panel.reference:
			_procedural = gait_panel
			pair = true
	_procedural.visible = pair and not _raw.visible
	_procedural.procedural = name == _procedural.clip_name
	_procedural.sync_switches(_procedural.procedural, _procedural.comparing)
	_variation.text = "Walk variation" if walking else "Idle variation"
	_variation.visible = (walking or name in IdlePreview.CLIPS) and not _raw.visible
	var enabled := _variation.visible and _variation.button_pressed and not (pair and _procedural.comparing)
	_tuning.visible = enabled and not walking
	_walk_controls.visible = enabled and walking
	_walk.active = _walk_controls.visible
	_walk.reset()
	_head_sway.active = enabled
	if enabled:
		var controls := _walk_controls if walking else _tuning
		_head_sway.sample(0.0, controls.values.head_sway)
	_arm_swing.active = _tuning.visible
	_look.active = _tuning.visible
	_look.stop()
	_tuning.glance_button.disabled = false
	_player.stop()
	if _raw.visible:
		_raw.load_source(_source_json(_entries[_procedural.reference] if name == _procedural.clip_name else entry))
		_label.text = "%s   %.1f s   Raw skeleton" % [name, _raw.player.current_animation_length]
		return
	if name == _procedural.clip_name:
		if not _procedural.rebuild():
			_label.text = _procedural.failure
			return
	else:
		_ensure_clip(name)
	if _tuning.visible:
		_idle_preview = IdlePreview.new()
		_idle_preview.settings = _tuning.values
		_idle_preview.prepare(_library, name, _skeleton, _manifest["humanoid_map"])
	_tweaks.set_clip(name)
	_tweaks.apply(name)
	_gait_variation.active = _gait_variation_on and _gait_variation_wanted(name)
	var duration: float = _player.get_animation(name).length
	var seconds: float = _tuning.values.normal if _tuning.visible else duration
	_player.play(StringName(name), 0.0, duration / seconds)
	_player.advance(0.0)
	_player.speed_scale = 0.0 if _pause.button_pressed else _speed
	_show_duration(seconds)
	_refresh_variation_info()


## Retargets a clip into the library the first time it is shown.
func _ensure_clip(name: String) -> void:
	if _library.has_animation(StringName(name)) or not _entries.has(name):
		return
	var entry: Dictionary = _entries[name]
	var clip := GvhmrPack.retarget(_source_json(entry), _skeleton, _manifest["humanoid_map"], _with_experiment(GvhmrPack.options_of(entry)))
	clip.loop_mode = Animation.LOOP_LINEAR
	if entry.has("json_path"): # a clip made from a video: its heading is whatever the video had, so it is turned to face the front (the rig's forward) like every other clip
		_face_front(clip)
	if bool(entry.get("straighten_legs", false)): # (`legs=0` shows a converted clip with GVHMR's own legs)
		_trim_stance(clip, float(entry.get("stance_trim", 3.0)))
	_library.add_animation(StringName(name), clip)


## Turns a clip about the vertical so that the pelvis' mean heading is the rig's forward (what the avatar faces at rest): the hips' rotation and position keys, every other bone is local to it.
func _face_front(clip: Animation) -> void:
	var hips_bone := _skeleton.find_bone("mixamorig_Hips")
	var rotation_track := -1
	var position_track := -1
	for t in clip.get_track_count():
		if String(clip.track_get_path(t)).get_slice(":", 1) == "mixamorig_Hips":
			if clip.track_get_type(t) == Animation.TYPE_ROTATION_3D:
				rotation_track = t
			elif clip.track_get_type(t) == Animation.TYPE_POSITION_3D:
				position_track = t
	if rotation_track < 0:
		return
	var left := (_skeleton.get_bone_global_rest(_skeleton.find_bone("mixamorig_LeftUpLeg")).origin - _skeleton.get_bone_global_rest(_skeleton.find_bone("mixamorig_RightUpLeg")).origin).normalized()
	var rest_forward := left.cross(Vector3.UP).normalized() # (what the avatar faces at rest)
	var parent := _skeleton.get_bone_parent(hips_bone)
	var parent_global := Quaternion.IDENTITY if parent < 0 else _skeleton.get_bone_global_rest(parent).basis.get_rotation_quaternion()
	var hips_forward := _skeleton.get_bone_global_rest(hips_bone).basis.get_rotation_quaternion().inverse() * rest_forward # (the same direction in the pelvis' own frame)
	var sum := Vector3.ZERO
	for k in clip.track_get_key_count(rotation_track):
		var forward: Vector3 = (parent_global * (clip.track_get_key_value(rotation_track, k) as Quaternion)) * hips_forward
		forward.y = 0.0
		sum += forward
	if sum.length() < 0.001:
		return
	var turn := Quaternion(Vector3.UP, sum.normalized().signed_angle_to(Vector3(rest_forward.x, 0.0, rest_forward.z).normalized(), Vector3.UP))
	var conjugate := parent_global.inverse() * turn * parent_global
	for k in clip.track_get_key_count(rotation_track):
		clip.track_set_key_value(rotation_track, k, (conjugate * (clip.track_get_key_value(rotation_track, k) as Quaternion)).normalized())
	if position_track >= 0:
		for k in clip.track_get_key_count(position_track):
			clip.track_set_key_value(position_track, k, conjugate * (clip.track_get_key_value(position_track, k) as Vector3))


## Leg correction seen from the front or the back: GVHMR's thighs go out and the shins come back in, an arch "( )", while the person in the video has straight legs. Every frame both bones of each leg are turned (about the
## character's forward axis) to the angle of the line from the hip to the ankle, less `degrees` of it so the feet stay no further apart than in the video. Each foot keeps its own orientation, the bend of the knee front to back is not touched.
func _trim_stance(clip: Animation, degrees: float) -> void:
	var bones := {"hips": "mixamorig_Hips", "ul": "mixamorig_LeftUpLeg", "ll": "mixamorig_LeftLeg", "fl": "mixamorig_LeftFoot", "ur": "mixamorig_RightUpLeg", "lr": "mixamorig_RightLeg", "fr": "mixamorig_RightFoot"}
	var tracks := {}
	for t in clip.get_track_count():
		if clip.track_get_type(t) == Animation.TYPE_ROTATION_3D:
			var bone := String(clip.track_get_path(t)).get_slice(":", 1)
			for key: String in bones:
				if bones[key] == bone:
					tracks[key] = t
	if tracks.size() != bones.size():
		print("TRIM: a leg track is missing (%d of %d): not changed" % [tracks.size(), bones.size()])
		return
	var hips := _skeleton.find_bone(bones["hips"])
	var left_hip := _skeleton.get_bone_global_rest(_skeleton.find_bone(bones["ul"])).origin
	var right_hip := _skeleton.get_bone_global_rest(_skeleton.find_bone(bones["ur"])).origin
	var left := (left_hip - right_hip).normalized()
	var forward := left.cross(Vector3.UP).normalized() # (x = left, y = up, z = forward)
	var parent := _skeleton.get_bone_parent(hips)
	var parent_global := Quaternion.IDENTITY if parent < 0 else _skeleton.get_bone_global_rest(parent).basis.get_rotation_quaternion()
	var trim := deg_to_rad(degrees)
	for side: Array in [["ul", "ll", "fl", 1.0], ["ur", "lr", "fr", -1.0]]:
		var sign: float = side[3]
		var knee_rest := _skeleton.get_bone_rest(_skeleton.find_bone(bones[side[1]])).origin # (the shin's place in the thigh's frame)
		var ankle_rest := _skeleton.get_bone_rest(_skeleton.find_bone(bones[side[2]])).origin
		var track_u: int = tracks[side[0]]
		for k in clip.track_get_key_count(track_u):
			var time := clip.track_get_key_time(track_u, k)
			var hips_global: Quaternion = parent_global * (clip.rotation_track_interpolate(tracks["hips"], time) as Quaternion)
			var upper: Quaternion = clip.track_get_key_value(track_u, k)
			var lower_index := clip.track_find_key(tracks[side[1]], time, Animation.FIND_MODE_NEAREST)
			var lower: Quaternion = clip.track_get_key_value(tracks[side[1]], lower_index)
			var foot_index := clip.track_find_key(tracks[side[2]], time, Animation.FIND_MODE_NEAREST)
			var foot: Quaternion = clip.track_get_key_value(tracks[side[2]], foot_index)
			var upper_global := hips_global * upper
			var lower_global := upper_global * lower
			var foot_global := lower_global * foot
			var thigh_vector := upper_global * knee_rest
			var shin_vector := lower_global * ankle_rest
			var line := _out_angle(thigh_vector + shin_vector, left, sign) # (the hip to ankle line, outward is +)
			var target := maxf(0.0, line - trim)
			var new_upper := Quaternion(forward, sign * (target - _out_angle(thigh_vector, left, sign))) * upper_global
			var new_lower := Quaternion(forward, sign * (target - _out_angle(shin_vector, left, sign))) * lower_global
			clip.track_set_key_value(track_u, k, (hips_global.inverse() * new_upper).normalized())
			clip.track_set_key_value(tracks[side[1]], lower_index, (new_upper.inverse() * new_lower).normalized())
			clip.track_set_key_value(tracks[side[2]], foot_index, (new_lower.inverse() * foot_global).normalized())


## The angle of a leg bone's vector from straight down, in the left-right plane: + when it points away from the body's middle line (`sign` +1 for the left leg, -1 for the right).
func _out_angle(vector: Vector3, left: Vector3, sign: float) -> float:
	return atan2(sign * vector.dot(left), -vector.dot(Vector3.UP))


func _refresh_variation_info() -> void:
	if not _viewer or (_idle_preview == null and not _walk.active):
		return
	_variation_info.show()
	var state := "Paused" if _pause.button_pressed else "Live"
	if _walk.active:
		_variation_info.text = "Walk variation   ·   %s\n%s\n%s" % [
				state, _walk.readout(), _head_sway.readout()]
		return
	_variation_info.text = "Idle variation   ·   %s\n%s\n%s\n%s\n%s" % [
			state, _idle_preview.readout(_player), _head_sway.readout(), _arm_swing.readout(),
			_look.readout()]


func _show_duration(seconds: float) -> void:
	var clip := _clips[_index]
	_label.text = "%s   %.1f s   %s" % [clip, seconds, _entries[clip].get("rating", "?")]


func _next() -> void:
	_index += 1
	_time = 0.0
	if _index >= _clips.size():
		print("REEL_MARKS ", JSON.stringify(_marks))
		get_tree().quit()
		return
	var name := _clips[_index]
	_marks.append([name, snappedf(float(_index) * _seconds, 0.01)])
	_label.text = name
	_player.play(StringName(name))
	var anim := _player.get_animation(StringName(name))
	_player.speed_scale = maxf(anim.length / _seconds, 0.5) if anim.length > _seconds else 1.0


func _unhandled_input(event: InputEvent) -> void:
	if not _viewer:
		return
	if event is InputEventMouseMotion and (event.button_mask & (MOUSE_BUTTON_MASK_LEFT | MOUSE_BUTTON_MASK_MIDDLE)) != 0:
		_yaw -= event.relative.x * 0.008
		_pitch = clampf(_pitch + event.relative.y * 0.008, -1.2, 1.4)
	elif event is InputEventMouseButton and event.pressed:
		if event.button_index == MOUSE_BUTTON_WHEEL_UP:
			_distance = maxf(_distance * 0.9, 0.8)
		elif event.button_index == MOUSE_BUTTON_WHEEL_DOWN:
			_distance = minf(_distance * 1.1, 14.0)


func _unhandled_key_input(event: InputEvent) -> void:
	if _viewer and event.is_pressed() and not event.is_echo() and not _clips.is_empty():
		if event.is_action(&"ui_right"):
			_step(1)
		elif event.is_action(&"ui_left"):
			_step(-1)


func _shoot(delta: float) -> void:
	_shot_time += delta
	if not _shot_views.is_empty():
		if _shot_time < 1.0:
			return
		if _view_frame == 0:
			_player.speed_scale = 0.0 # (frozen: every view shows the same pose)
		var k := _view_frame / 3
		if k >= _shot_views.size():
			get_tree().quit()
			return
		if _view_frame % 3 == 0:
			_yaw = deg_to_rad(_shot_views[k].x)
			_pitch = deg_to_rad(_shot_views[k].y)
		elif _view_frame % 3 == 2:
			DirAccess.make_dir_recursive_absolute(_shot_dir)
			get_viewport().get_texture().get_image().save_png("%s/%s_v%d_yaw%d_pitch%d.png" % [_shot_dir, _clips[_index], k, roundi(_shot_views[k].x), roundi(_shot_views[k].y)])
		_view_frame += 1
		return
	var marks := [0.4, 1.0, 1.6]
	if _shot_taken < marks.size() and _shot_time >= marks[_shot_taken]:
		DirAccess.make_dir_recursive_absolute(_shot_dir)
		get_viewport().get_texture().get_image().save_png("%s/%s_%d_yaw%d.png" % [_shot_dir, _clips[_index], _shot_taken, roundi(rad_to_deg(_yaw))])
		_shot_taken += 1
	if _shot_time >= 2.0:
		var next := _shot_clips.find(_clips[_index]) + 1
		_shot_time = 0.0
		_shot_taken = 0
		if next >= _shot_clips.size():
			get_tree().quit()
		else:
			_select_clip(_shot_clips[next])


## The character goes under a CharacterBody3D (the IK's host) on a collision floor, through a stub that answers what a PlayerBody would.
func _ik_attach(avatar: Node3D) -> void:
	_ik_host = CharacterBody3D.new()
	_ik_host.collision_layer = 0
	_ik_host.collision_mask = 1
	var capsule := CollisionShape3D.new()
	capsule.shape = CapsuleShape3D.new()
	(capsule.shape as CapsuleShape3D).radius = 0.35
	(capsule.shape as CapsuleShape3D).height = 1.8
	capsule.position.y = 0.9
	_ik_host.add_child(capsule)
	_ik_stub = IK_STUB.new()
	_ik_stub.name = &"Body"
	_ik_host.add_child(_ik_stub)
	_ik_stub.add_child(avatar)
	_ik_stub.character = avatar
	add_child(_ik_host)
	var ground := StaticBody3D.new()
	var shape := CollisionShape3D.new()
	shape.shape = WorldBoundaryShape3D.new()
	ground.add_child(shape)
	add_child(ground)


func _ik_install(manifest: Dictionary, on: bool) -> void:
	if not ClassDB.class_exists(&"FootIKV2Modifier"):
		push_warning("FootIKV2Modifier is not registered: no Foot IK toggle")
		return
	_ik_stub.humanoid_map = manifest["humanoid_map"]
	_ik_stub.anim_player = _player
	_ik_mod = ClassDB.instantiate(&"FootIKV2Modifier")
	_ik_mod.name = &"FootIKV2"
	_ik_mod.player_body = _ik_stub
	_ik_mod.enabled = on
	if _ankleh >= 0.0:
		_ik_mod.ankle_height = _ankleh
	_skeleton.add_child(_ik_mod) # last, so it corrects what every other modifier produced


func _toggle_ik(on: bool) -> void:
	_ik_mod.enabled = on
	_ik_mod.reset_state()


## Net travel of a converted clip in metres per second (the clip is shown in place, but the IK decides stance and steps by the speed of the body).
func _clip_speed(clip: String) -> float:
	if _ik_speeds.has(clip):
		return _ik_speeds[clip]
	var speed := 0.0
	var path := String((_entries.get(clip, {}) as Dictionary).get("json_path", ""))
	if path != "":
		var data: Variant = JSON.parse_string(FileAccess.get_file_as_string(path))
		if data is Dictionary and (data["transl"] as Array).size() > 1:
			var first: Array = data["transl"][0]
			var last: Array = data["transl"][-1]
			speed = Vector2(float(last[0]) - float(first[0]), float(last[2]) - float(first[2])).length() / (float(int(data["frames"]) - 1) / float(data["fps"]))
	_ik_speeds[clip] = speed
	return speed


## `knees=1` (with `clip=Name`, `ik=0|1`): over the clip's second 0.5 to 5.0, the knee angle (interior, 180 = straight), the pelvis and the ankles' height of the FINAL pose (modifiers included), then quit.
func _knee_sample() -> void:
	var map: Dictionary = _manifest["humanoid_map"]
	var bones := {}
	for role: String in ["Hips", "LeftUpLeg", "LeftLeg", "LeftFoot", "RightUpLeg", "RightLeg", "RightFoot"]:
		bones[role] = _skeleton.find_bone(String(map.get(role, role)))
	var pose := func(role: String) -> Vector3: # (the modifier's final pose, global in the skeleton: it is filled with IK on or off; the plain bone pose does not show the IK)
		var bone: int = bones[role]
		if _ik_mod != null and _ik_mod.final_pose.has(bone):
			return (_ik_mod.final_pose[bone] as Transform3D).origin
		return _skeleton.get_bone_global_pose(bone).origin
	var row := {}
	row["pelvis"] = pose.call("Hips").y
	for side: String in ["Left", "Right"]:
		var hip: Vector3 = pose.call(side + "UpLeg")
		var knee: Vector3 = pose.call(side + "Leg")
		var foot: Vector3 = pose.call(side + "Foot")
		row[side + "_knee"] = rad_to_deg((hip - knee).angle_to(foot - knee))
		row[side + "_ankle"] = foot.y
	if _ik_mod != null:
		row["pelvis_drop"] = float(_ik_mod.debug_pelvis_drop)
		if _knee_trace: # one line per frame: per leg the animated ankle, the final ankle (height above the floor), the plant weight, the state and the skip reason
			var line := "TRACE t=%.2f drop=%.3f" % [_knee_time, float(_ik_mod.debug_pelvis_drop)]
			for side: StringName in [&"left", &"right"]:
				var animated: Variant = _ik_mod.debug_animated_ankle.get(side)
				var target: Variant = _ik_mod.debug_target.get(side)
				line += " | %s anim_y=%s target_y=%s plant=%s state=%s skip=%s" % [side, "%.3f" % animated.y if animated is Vector3 else str(animated), "%.3f" % target.y if target is Vector3 else str(target), str(_ik_mod.debug_plant_weight.get(side)), str(_ik_mod.debug_state.get(side)), str(_ik_mod.debug_skip_reason.get(side))]
				line += " plan=%.3f reach=%s" % [float((_ik_mod.debug_stance_plan.get(side) as Array)[0][1]) if _ik_mod.debug_stance_plan.has(side) else -1.0, str(_ik_mod.debug_reach_check.get(side))]
			print(line)
	for key: String in row:
		if not _knee_stats.has(key):
			_knee_stats[key] = [0.0, 1e9, -1e9, 0]
		var s: Array = _knee_stats[key]
		var v := float(row[key])
		s[0] += v
		s[1] = minf(s[1], v)
		s[2] = maxf(s[2], v)
		s[3] += 1


func _knee_report() -> void:
	var line := "KNEES clip=%s ik=%s ankle_height=%.3f" % [_clips[_index], str(_ik_mod != null and _ik_mod.enabled), float(_ik_mod.ankle_height) if _ik_mod != null else 0.0]
	for key: String in _knee_stats:
		var s: Array = _knee_stats[key]
		line += "  %s %.3f [%.3f..%.3f]" % [key, s[0] / s[3], s[1], s[2]]
	print(line)
	get_tree().quit()


func _physics_process(_delta: float) -> void:
	if _ik_host == null:
		return
	# The body really walks (the IK plants a foot in the WORLD: a body that stands still while the clip drags the foot back would look like a stretched leg to it). The camera follows the hips; the floor mesh follows the body.
	var speed := _clip_speed(_clips[_index]) if _index >= 0 and _index < _clips.size() else 0.0
	_ik_host.velocity = Vector3(0.0, -1.0, speed) # (the avatar looks along +Z)
	_ik_host.move_and_slide()
	if _floor_mesh != null:
		_floor_mesh.global_position = Vector3(snappedf(_ik_host.global_position.x, 10.0), 0.0, snappedf(_ik_host.global_position.z, 10.0))


func _process(delta: float) -> void:
	if _scrub != null and _player != null and _player.current_animation != "" and not _scrubbing:
		_scrub_updating = true # (the slider follows the clip; its own value_changed must not seek back)
		_scrub.max_value = _player.current_animation_length
		_scrub.value = _player.current_animation_position
		_scrub_updating = false
	if _scrub_label != null and _player != null and _player.current_animation != "":
		_scrub_label.text = "%.2f / %.2f s" % [_player.current_animation_position, _player.current_animation_length]
	if _viewer and _knees:
		_knee_time += delta
		if _knee_time > 5.0:
			_knee_report()
		elif _knee_time > 0.5:
			_knee_sample()
	_yaw += deg_to_rad(_spin) * delta # (`spin=` degrees per second: a slow turn around the character, for recordings)
	if _viewer and _walk.active and not _pause.button_pressed:
		_walk.sample(delta)
		_head_sway.sample(delta, _walk_controls.values.head_sway)
	if _idle_preview != null and not _pause.button_pressed:
		_head_sway.sample(delta, _tuning.values.head_sway)
		_arm_swing.sample(delta, _tuning.values.arm_swing)
		_look.sample(delta, _tuning.values.glance)
		_tuning.glance_button.disabled = _look.playing
		var seconds := _idle_preview.update(_player)
		if seconds > 0.0:
			_show_duration(seconds)
	_refresh_variation_info()
	if _viewer and _procedural != null and _procedural.visible and _player.current_animation != "":
		_procedural.update_readout(_player.current_animation_position, _clips[_index] == _procedural.clip_name)
	if _viewer and _raw.visible:
		_raw.update_pose(0.0 if _pause.button_pressed else delta)
	if _viewer and _shot_dir != "" and not _shot_clips.is_empty():
		_shoot(delta)
	if not _viewer:
		_time += delta
		if _time >= _seconds:
			_next()
	var shown := _raw.skeleton if _viewer and _raw.visible else _skeleton
	if shown != null and shown.get_bone_count() > 0:
		var hips := shown.global_transform * shown.get_bone_global_pose(0).origin
		_focus = _focus.lerp(Vector3(hips.x, clampf(hips.y, 0.8, 2.5), hips.z), clampf(delta * 5.0, 0.0, 1.0))
	if _viewer:
		_camera.look_at_from_position(_focus + Vector3(sin(_yaw) * cos(_pitch), sin(_pitch), cos(_yaw) * cos(_pitch)) * _distance, _focus)
	else:
		_camera.look_at_from_position(_focus + Vector3(2.6, 0.5, 3.4), _focus)


var _experiment := {} # `collar_limit=15` on the command line: a retarget option to try

func _with_experiment(options: Dictionary) -> Dictionary:
	for key: String in _experiment:
		options[key] = _experiment[key]
	return options

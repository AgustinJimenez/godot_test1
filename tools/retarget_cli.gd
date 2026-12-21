extends SceneTree

## Standalone CLI: retargets one clip from a source FBX/GLB skeleton onto any
## catalog character's skeleton via HumanoidRetargeter, saving the result as
## a .res Animation resource. No live editor/mcp_bridge round trip needed -
## the source and target files just need to already be imported Godot
## resources under res:// (e.g. via `godot --headless --import`).
##
## For a UE-Mannequin/ALS-style source (pelvis, clavicle_l, hand_r, ...),
## PlayerBody.bone_map() already is the source-role-map HumanoidRetargeter
## expects - reused directly rather than re-derived. A source using a
## different convention would need its own role map built via
## HumanoidRetargeter.detect_bone_prefix()/prefix_role_map() instead.
##
## Usage (catalog character, via manifest):
##   godot --headless --script res://tools/retarget_cli.gd -- \
##       source=res://path/to/clip.fbx [source_anim=<name, default: first found>] \
##       target_manifest=res://path/to/Character.character.json \
##       output=res://path/to/output.res [force_loop=true]
##
## Usage (any model, no catalog entry needed - bone map auto-detected the same
## way PlayerBody._detect_target_humanoid_map() does for a character with no
## catalog entry):
##   godot --headless --script res://tools/retarget_cli.gd -- \
##       source=res://path/to/clip.fbx target_model=res://path/to/model.fbx \
##       output=res://path/to/output.res [force_loop=true]
##
## Pass additive=true for a clip authored as a delta-from-rest-pose (e.g.
## ALS_N_SecondaryMotion) rather than an absolute pose - see
## HumanoidRetargeter.retarget_additive_clip()'s own doc comment for why this
## needs a different retarget path, not just a different runtime blend.


func _initialize() -> void:
	var options := _parse_args()
	var has_manifest := options.has("target_manifest")
	var has_target_model := options.has("target_model")
	if has_manifest == has_target_model:
		push_error("Pass exactly one of target_manifest= or target_model=")
		quit(1)
		return
	var missing := _missing_required(options, ["source", "output"])
	if not missing.is_empty():
		push_error("Missing required argument(s): %s" % ", ".join(missing))
		quit(1)
		return

	var target: Dictionary = (
			_load_target_from_manifest(String(options["target_manifest"])) if has_manifest
			else _load_target_from_model(String(options["target_model"])))
	if target.is_empty():
		quit(1)
		return
	var source: Dictionary = _load_source(
			String(options["source"]), String(options.get("source_anim", "")))
	if source.is_empty():
		(target["root"] as Node).free()
		quit(1)
		return

	var force_loop: bool = String(options.get("force_loop", "false")) == "true"
	var additive: bool = String(options.get("additive", "false")) == "true"
	# Source convention: PlayerBody.bone_map() is the UE/ALS (pelvis, clavicle_l, ...) source map.
	# A Mixamo-style source ("<prefix>Hips", e.g. mixamorig10_Hips) uses prefix+canonical-role names
	# instead, so derive its role map from the detected prefix (HumanoidRetargeter's own Mixamo path).
	var source_role_map: Dictionary = ALS_SOURCE_ROLE_MAP
	if (source["skeleton"] as Skeleton3D).find_bone(&"left_collar") >= 0:
		source_role_map = SMPLX_SOURCE_ROLE_MAP # (a GVHMR clip: SMPL-X bone names)
	var source_prefix = HumanoidRetargeter.detect_bone_prefix(source["skeleton"] as Skeleton3D)
	if source_role_map != SMPLX_SOURCE_ROLE_MAP and source_prefix is String and not (source_prefix as String).is_empty():
		var prefix_map := HumanoidRetargeter.prefix_role_map(
				source["skeleton"] as Skeleton3D, source_prefix as String)
		if not prefix_map.is_empty():
			source_role_map = prefix_map
			print("[retarget_cli] source prefix '%s' -> %d bones" % [source_prefix, prefix_map.size()])
	var config := HumanoidRetargeter.build_bone_map_config(
			source_role_map, target["humanoid_map"] as Dictionary)
	var retargeted := (
			HumanoidRetargeter.retarget_additive_clip(source["skeleton"] as Skeleton3D,
					source["animation"] as Animation, target["skeleton"] as Skeleton3D,
					config, force_loop) if additive
			else HumanoidRetargeter.retarget_clip(source["skeleton"] as Skeleton3D,
					source["animation"] as Animation, target["skeleton"] as Skeleton3D,
					config, force_loop))

	(source["root"] as Node).free()
	(target["root"] as Node).free()

	var output_path: String = options["output"]
	if not _save_retargeted(retargeted, output_path):
		quit(1)
		return
	print("RETARGET_OK: %s -> %s (length=%.3f tracks=%d)" % [
		options["source"], output_path, retargeted.length, retargeted.get_track_count(),
	])
	quit()


## Loads and validates the target character's manifest, then its model/skeleton via
## _load_target_skeleton(). Returns an empty Dictionary (having already push_error'd the
## specific reason) on any failure, or {"root": Node, "skeleton": Skeleton3D,
## "humanoid_map": Dictionary} on success.
func _load_target_from_manifest(manifest_path: String) -> Dictionary:
	var manifest := _load_manifest(manifest_path)
	if manifest.is_empty():
		return {}
	var humanoid_map: Dictionary = manifest.get("humanoid_map", {})
	var target_model_path: String = manifest.get("model_path", "")
	if humanoid_map.is_empty() or target_model_path.is_empty():
		push_error("Target manifest has no humanoid_map/model_path: %s" % manifest_path)
		return {}
	var loaded := _load_target_skeleton(target_model_path)
	if loaded.is_empty():
		return {}
	loaded["humanoid_map"] = humanoid_map
	return loaded


## Loads a target model directly (no catalog manifest) and auto-detects its bone map the
## same way PlayerBody._detect_target_humanoid_map() falls back to for a character with no
## characters/*.json catalog entry. Returns an empty Dictionary (having already
## push_error'd the specific reason) on any failure, or {"root": Node, "skeleton":
## Skeleton3D, "humanoid_map": Dictionary} on success.
func _load_target_from_model(target_model_path: String) -> Dictionary:
	var loaded := _load_target_skeleton(target_model_path)
	if loaded.is_empty():
		return {}
	var target_skeleton: Skeleton3D = loaded["skeleton"]
	var prefix = HumanoidRetargeter.detect_bone_prefix(target_skeleton)
	var humanoid_map: Dictionary = (
			CharacterEditorRigHandler.auto_map(target_skeleton) if prefix == null or prefix == "B-"
			else CharacterEditorRigHandler.full_map_from_prefix(target_skeleton, prefix))
	if humanoid_map.is_empty():
		push_error("Could not auto-detect a bone map for: %s" % target_model_path)
		(loaded["root"] as Node).free()
		return {}
	loaded["humanoid_map"] = humanoid_map
	return loaded


## Shared by both target-loading paths: instantiates target_model_path and finds its
## Skeleton3D. Returns an empty Dictionary (having already push_error'd the specific
## reason) on any failure, or {"root": Node, "skeleton": Skeleton3D} on success.
func _load_target_skeleton(target_model_path: String) -> Dictionary:
	var target_root: Node = _instantiate(target_model_path)
	if target_root == null:
		return {}
	var target_skeleton: Skeleton3D = target_root.find_child("Skeleton3D", true, false)
	if target_skeleton == null:
		push_error("Target model has no Skeleton3D: %s" % target_model_path)
		target_root.free()
		return {}
	return {"root": target_root, "skeleton": target_skeleton}


## Loads and validates the source clip's skeleton/animation. Returns an empty Dictionary
## (having already push_error'd the specific reason) on any failure, or
## {"root": Node, "skeleton": Skeleton3D, "animation": Animation} on success.
func _load_source(source_path: String, source_anim_name: String) -> Dictionary:
	var source_root: Node = _instantiate(source_path)
	if source_root == null:
		return {}
	var source_skeleton: Skeleton3D = source_root.find_child("Skeleton3D", true, false)
	var source_ap: AnimationPlayer = source_root.find_child("AnimationPlayer", true, false)
	if source_skeleton == null or source_ap == null:
		push_error("Source has no Skeleton3D/AnimationPlayer: %s" % source_path)
		source_root.free()
		return {}
	var source_animation := _find_animation(source_ap, source_anim_name)
	if source_animation == null:
		push_error("Could not find source animation '%s' in %s" % [source_anim_name, source_path])
		source_root.free()
		return {}
	return {"root": source_root, "skeleton": source_skeleton, "animation": source_animation}


func _save_retargeted(retargeted: Animation, output_path: String) -> bool:
	var directory := output_path.get_base_dir()
	if not DirAccess.dir_exists_absolute(directory):
		DirAccess.make_dir_recursive_absolute(directory)
	var save_result := ResourceSaver.save(retargeted, output_path)
	if save_result != OK:
		push_error("Could not save retargeted animation: %s" % error_string(save_result))
		return false
	return true


func _parse_args() -> Dictionary:
	var options := {}
	for argument in OS.get_cmdline_user_args():
		if "=" in argument:
			options[argument.get_slice("=", 0)] = argument.get_slice("=", 1)
	return options


func _missing_required(options: Dictionary, required: PackedStringArray) -> PackedStringArray:
	var missing := PackedStringArray()
	for key in required:
		if not options.has(key):
			missing.append(key)
	return missing


func _load_manifest(manifest_path: String) -> Dictionary:
	var file := FileAccess.open(manifest_path, FileAccess.READ)
	if file == null:
		push_error("Could not open target manifest: %s" % manifest_path)
		return {}
	var parsed: Variant = JSON.parse_string(file.get_as_text())
	if not parsed is Dictionary:
		push_error("Target manifest is not valid JSON: %s" % manifest_path)
		return {}
	return parsed


func _instantiate(path: String) -> Node:
	var packed := load(path) as PackedScene
	if packed == null:
		push_error("Could not load as PackedScene: %s" % path)
		return null
	return packed.instantiate()


## SMPL-X source skeleton (GVHMR clips exported by E:/repo/gvhmr gvhmr_blender_fbx.py): body joints only,
## the SMPL-X fingers (left_hand_0..14) are not mapped - GVHMR does not recover them.
const SMPLX_SOURCE_ROLE_MAP: Dictionary = {
	&"pelvis": &"Hips",
	&"spine1": &"Spine",
	&"spine2": &"Spine1",
	&"spine3": &"Spine2",
	&"neck": &"Neck",
	&"head": &"Head",
	&"left_collar": &"LeftShoulder",
	&"left_shoulder": &"LeftArm",
	&"left_elbow": &"LeftForeArm",
	&"left_wrist": &"LeftHand",
	&"right_collar": &"RightShoulder",
	&"right_shoulder": &"RightArm",
	&"right_elbow": &"RightForeArm",
	&"right_wrist": &"RightHand",
	&"left_hip": &"LeftUpLeg",
	&"left_knee": &"LeftLeg",
	&"left_ankle": &"LeftFoot",
	&"left_foot": &"LeftToeBase",
	&"right_hip": &"RightUpLeg",
	&"right_knee": &"RightLeg",
	&"right_ankle": &"RightFoot",
	&"right_foot": &"RightToeBase",
}

## Deliberate duplicate of PlayerBody.bone_map()'s non-finger-leaf entries,
## not a reference to it - matches HumanoidRetargeter's own stated policy
## ("Duplicated on purpose; do not merge back into player_body.gd") so this
## standalone tool never has to load player_body.gd's class at all (that
## script requires the PlayerProfile autoload, which --script mode does not
## initialize, and referencing it here previously produced a noisy
## "Identifier not found: PlayerProfile" compile error on every run even
## though PlayerBody.bone_map()'s own data still resolved correctly).
##
## Two differences from PlayerBody.bone_map(), confirmed by diffing every key
## against this project's own exported ALS skeleton (assets/models/
## als_mannequin_standalone/AnimMan.fbx):
## - "head" is lowercase here (PlayerBody.bone_map() has "Head" capitalized,
##   which resolves to no bone at all on this rig and hard-crashes
##   retarget_clip's required head/facing computation with a -1 bone index -
##   unlike a missing hand/finger entry, which that function's per-bone loop
##   just skips harmlessly).
## - the ten "_04_leaf_" fingertip entries are omitted entirely - this rig
##   has no such bones (its finger chains stop at 3 joints), so leaving them
##   in would just be silently-skipped dead entries; omitted for clarity.
const ALS_SOURCE_ROLE_MAP: Dictionary = {
	&"pelvis": &"Hips",
	&"spine_01": &"Spine",
	&"spine_02": &"Spine1",
	&"spine_03": &"Spine2",
	&"neck_01": &"Neck",
	&"head": &"Head",
	&"clavicle_r": &"RightShoulder",
	&"upperarm_r": &"RightArm",
	&"lowerarm_r": &"RightForeArm",
	&"hand_r": &"RightHand",
	&"index_01_r": &"RightHandIndex1",
	&"index_02_r": &"RightHandIndex2",
	&"index_03_r": &"RightHandIndex3",
	&"middle_01_r": &"RightHandMiddle1",
	&"middle_02_r": &"RightHandMiddle2",
	&"middle_03_r": &"RightHandMiddle3",
	&"pinky_01_r": &"RightHandPinky1",
	&"pinky_02_r": &"RightHandPinky2",
	&"pinky_03_r": &"RightHandPinky3",
	&"ring_01_r": &"RightHandRing1",
	&"ring_02_r": &"RightHandRing2",
	&"ring_03_r": &"RightHandRing3",
	&"thumb_01_r": &"RightHandThumb1",
	&"thumb_02_r": &"RightHandThumb2",
	&"thumb_03_r": &"RightHandThumb3",
	&"clavicle_l": &"LeftShoulder",
	&"upperarm_l": &"LeftArm",
	&"lowerarm_l": &"LeftForeArm",
	&"hand_l": &"LeftHand",
	&"index_01_l": &"LeftHandIndex1",
	&"index_02_l": &"LeftHandIndex2",
	&"index_03_l": &"LeftHandIndex3",
	&"middle_01_l": &"LeftHandMiddle1",
	&"middle_02_l": &"LeftHandMiddle2",
	&"middle_03_l": &"LeftHandMiddle3",
	&"pinky_01_l": &"LeftHandPinky1",
	&"pinky_02_l": &"LeftHandPinky2",
	&"pinky_03_l": &"LeftHandPinky3",
	&"ring_01_l": &"LeftHandRing1",
	&"ring_02_l": &"LeftHandRing2",
	&"ring_03_l": &"LeftHandRing3",
	&"thumb_01_l": &"LeftHandThumb1",
	&"thumb_02_l": &"LeftHandThumb2",
	&"thumb_03_l": &"LeftHandThumb3",
	&"thigh_r": &"RightUpLeg",
	&"calf_r": &"RightLeg",
	&"foot_r": &"RightFoot",
	&"ball_r": &"RightToeBase",
	&"thigh_l": &"LeftUpLeg",
	&"calf_l": &"LeftLeg",
	&"foot_l": &"LeftFoot",
	&"ball_l": &"LeftToeBase",
}


func _find_animation(anim_player: AnimationPlayer, requested_name: String) -> Animation:
	for lib_name in anim_player.get_animation_library_list():
		var lib := anim_player.get_animation_library(lib_name)
		for anim_name in lib.get_animation_list():
			if requested_name.is_empty() or String(anim_name) == requested_name:
				return lib.get_animation(anim_name)
	return null

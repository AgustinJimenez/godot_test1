class_name HumanoidRetargeter
extends RefCounted

## Generic version of PlayerBody's UAL retarget engine (see player_body.gd's
## _retarget_clip and docs/task_history/ual_animation_retargeting.md for the
## full debugging history behind this exact math) - extracted as a
## standalone utility instead of shared code, deliberately, so nothing here
## can ever regress the already-hardened, gameplay-critical player rig.
## Duplicated on purpose; do not merge back into player_body.gd.
##
## Used to retarget Human Basic Motions FREE's "B-"-prefixed Blender-rigify
## skeleton onto the mixamorig7_-prefixed Ch08/10/15_nonPBR characters,
## which share the standard Mixamo skeleton SHAPE (same hierarchy depth and
## joint layout as MotusMan/Unreal Mannequin) but not the naming convention.
##
## Callers describe both skeletons via a BoneMapConfig instead of hardcoded
## bone name constants (contrast player_body.gd's BONE_MAP/SWING_BONES/
## HAND_BONES module-level consts), since this utility has no fixed source
## or target rig of its own.

const RETARGET_SAMPLE_HZ := 30.0
## An arm whose rest direction (shoulder to hand) differs from the source's by more than this (rad, about 20 degrees) always gets the arm matching,
## even for a clip retargeted without it: a T-pose clip lowers the arms 90 degrees from the horizontal, which on an A-pose body swings them past the body (crossed).
const ARM_REST_GAP := 0.35


## - bone_map: source bone name -> target bone name, covering every bone
##   that should carry rotation (mirrors player_body.gd's BONE_MAP).
## - hips_source / hips_target: carries the root position track.
## - head_source / head_target, shoulder_l_source / shoulder_l_target,
##   shoulder_r_source / shoulder_r_target: only used to compute each rig's
##   own rest "facing" direction, for the arm IK's direction_map.
## - arm_chains: Array of Dictionary, one per arm, each with keys
##   source_hand, target_shoulder, target_arm, target_forearm, target_hand -
##   mirrors _match_arm_skeleton_positions' hardcoded Left/Right loop.
class BoneMapConfig:
	var bone_map: Dictionary = {}
	var hips_source: StringName
	var hips_target: StringName
	var head_source: StringName
	var head_target: StringName
	var shoulder_l_source: StringName
	var shoulder_l_target: StringName
	var shoulder_r_source: StringName
	var shoulder_r_target: StringName
	var arm_chains: Array[Dictionary] = []


## Moved here from character_editor_import_handler.gd's own former private
## copy (now calls this instead) - genuinely shared, not tool-only, once
## player_body.gd also needed it to detect an arbitrary character_scene's
## convention instead of assuming MotusMan's specifically (see
## CURRENT_TASK.md's Phase 4). Mixamo-family rigs (the vast majority) all
## name their hip bone "<prefix>Hips" where prefix is "", "mixamorig_", or
## "mixamorig<N>_" for some number N - detected here by searching for
## whichever bone ends in "Hips" and taking what's left after stripping it,
## rather than assuming bone 0 specifically (MotusMan has an extra non-Hips
## "Root" bone at index 0). Human Basic Motions FREE-style rigs use "B-hips"
## instead - detected as a special case since it doesn't fit the
## "<prefix>Hips" pattern. Returns null for anything else: this only covers
## the two conventions this project already knows how to retarget from, not
## truly arbitrary skeletons.
static func detect_bone_prefix(skeleton: Skeleton3D):
	for i in skeleton.get_bone_count():
		var name := skeleton.get_bone_name(i)
		if name == "B-hips":
			return "B-"
		if name.ends_with("Hips") and not name.begins_with("B-"):
			return name.substr(0, name.length() - "Hips".length())
	return null


## Inverse of character_editor_rig_handler.gd's full_map_from_prefix: that
## produces role -> prefix+role for a *target* skeleton (a catalog entry's
## humanoid_map); this produces prefix+role -> role for a *source* rig -
## the shape build_bone_map_config's source_role_map parameter expects
## (mirrors player_body.gd's BONE_MAP). For a source whose own naming is
## already "some known prefix + canonical role" (e.g. the Mixamo action
## pack humanoid_actor.gd borrows locomotion from) rather than an
## unrelated naming convention needing an explicit table (UAL/Unreal
## Mannequin, which is why BONE_MAP is hand-written instead of computed).
static func prefix_role_map(skeleton: Skeleton3D, prefix: String) -> Dictionary:
	var result := {}
	for bone_index in skeleton.get_bone_count():
		var bone_name := String(skeleton.get_bone_name(bone_index))
		if bone_name.begins_with(prefix):
			result[StringName(bone_name)] = bone_name.trim_prefix(prefix)
	return result


## Builds a BoneMapConfig retargeting an arbitrary source clip's skeleton
## onto any catalog character - source_role_map describes the SOURCE
## skeleton's own bone names via canonical role (e.g. player_body.gd's
## BONE_MAP: "pelvis" -> "Hips", "clavicle_l" -> "LeftShoulder", ...; MotusMan's
## own bone names happen to equal the canonical roles, which is why BONE_MAP's
## values read as if they were target names - they're really role names).
## humanoid_map is a catalog entry's own role -> that skeleton's bone name
## (e.g. CharacterCatalog manifests' "humanoid_map" field). Every role in
## source_role_map that also exists in humanoid_map becomes one bone_map
## entry; a role missing from humanoid_map is simply not retargeted, the
## same way player_body.gd already skips a BONE_MAP entry whose target bone
## doesn't exist on the loaded skeleton.
static func build_bone_map_config(
		source_role_map: Dictionary, humanoid_map: Dictionary) -> BoneMapConfig:
	var config := BoneMapConfig.new()
	for source_name: StringName in source_role_map:
		var role := String(source_role_map[source_name])
		if humanoid_map.has(role):
			config.bone_map[source_name] = StringName(humanoid_map[role])
	config.hips_source = _role_source_name(source_role_map, "Hips")
	config.hips_target = StringName(humanoid_map.get("Hips", ""))
	config.head_source = _role_source_name(source_role_map, "Head")
	config.head_target = StringName(humanoid_map.get("Head", ""))
	config.shoulder_l_source = _role_source_name(source_role_map, "LeftShoulder")
	config.shoulder_l_target = StringName(humanoid_map.get("LeftShoulder", ""))
	config.shoulder_r_source = _role_source_name(source_role_map, "RightShoulder")
	config.shoulder_r_target = StringName(humanoid_map.get("RightShoulder", ""))
	for side in ["Left", "Right"]:
		var hand_source := _role_source_name(source_role_map, side + "Hand")
		var forearm_source := _role_source_name(source_role_map, side + "ForeArm")
		if hand_source == &"" or forearm_source == &"" or not humanoid_map.has(side + "Shoulder"):
			continue
		config.arm_chains.append({
			"source_hand": String(hand_source),
			"source_forearm": String(forearm_source),
			"target_shoulder": humanoid_map.get(side + "Shoulder", ""),
			"target_arm": humanoid_map.get(side + "Arm", ""),
			"target_forearm": humanoid_map.get(side + "ForeArm", ""),
			"target_hand": humanoid_map.get(side + "Hand", ""),
		})
	return config


static func _role_source_name(source_role_map: Dictionary, role: String) -> StringName:
	for source_name: StringName in source_role_map:
		if String(source_role_map[source_name]) == role:
			return source_name
	return &""


## Mirrors player_body.gd's _retarget_clip (use_humanoid_retarget path
## only - the legacy delta/swing comparison modes that method also supports
## are debug-only scaffolding from the original UAL investigation and have
## no reason to exist twice).
static func retarget_clip(src_skeleton: Skeleton3D, src_animation: Animation,
		target_skeleton: Skeleton3D, config: BoneMapConfig,
		force_loop: bool = false, match_arm_positions: bool = true,
		direction_chains: Array = [], hip_axis: Array = [], foot_lock: Dictionary = {}) -> Animation:
	var bone_tracks: Dictionary = {}
	for t in src_animation.get_track_count():
		var path := src_animation.track_get_path(t)
		if path.get_subname_count() == 0:
			continue
		var bone_name := StringName(path.get_subname(0))
		if not bone_tracks.has(bone_name):
			bone_tracks[bone_name] = {}
		var track_type := src_animation.track_get_type(t)
		if track_type == Animation.TYPE_ROTATION_3D:
			bone_tracks[bone_name]["rot"] = t
		elif track_type == Animation.TYPE_POSITION_3D:
			bone_tracks[bone_name]["pos"] = t

	var anim := Animation.new()
	anim.length = src_animation.length
	anim.loop_mode = Animation.LOOP_LINEAR if force_loop else src_animation.loop_mode

	var out_rot_track: Dictionary = {}
	for src_name: StringName in config.bone_map:
		var target_name: StringName = config.bone_map[src_name]
		if (not bone_tracks.has(src_name) or target_skeleton.find_bone(target_name) < 0
				or src_skeleton.find_bone(src_name) < 0):
			continue
		var track := anim.add_track(Animation.TYPE_ROTATION_3D)
		anim.track_set_path(track, NodePath(String(target_skeleton.name) + ":" + String(target_name)))
		out_rot_track[target_name] = track
	var out_pos_track := -1
	if bone_tracks.has(config.hips_source):
		out_pos_track = anim.add_track(Animation.TYPE_POSITION_3D)
		anim.track_set_path(out_pos_track,
				NodePath(String(target_skeleton.name) + ":" + String(config.hips_target)))

	var source_hips := src_skeleton.find_bone(config.hips_source)
	var target_hips := target_skeleton.find_bone(config.hips_target)
	var position_scale := 1.0
	if source_hips >= 0 and target_hips >= 0:
		var source_height := src_skeleton.get_bone_global_rest(source_hips).origin.length()
		var target_height := target_skeleton.get_bone_global_rest(target_hips).origin.length()
		if source_height > 0.0001:
			position_scale = target_height / source_height
	var source_facing := _skeleton_rest_facing(src_skeleton, config.hips_source,
			config.head_source, config.shoulder_l_source, config.shoulder_r_source)
	var target_facing := _skeleton_rest_facing(target_skeleton, config.hips_target,
			config.head_target, config.shoulder_l_target, config.shoulder_r_target)
	var source_to_target_facing := Basis(Vector3.UP,
			source_facing.signed_angle_to(target_facing, Vector3.UP))
	var arm_position_scale := (
			_skeleton_height(target_skeleton, config.hips_target, config.head_target)
			/ maxf(_skeleton_height(src_skeleton, config.hips_source, config.head_source), 0.0001))
	var arm_rest_differs := _arm_rest_differs(src_skeleton, target_skeleton, config)
	var arm_config := _with_source_forearms(src_skeleton, config) if arm_rest_differs else config
	var sample_count := int(ceil(src_animation.length * RETARGET_SAMPLE_HZ)) + 1
	var foot_pins: Array = [Vector3.ZERO, Vector3.ZERO]
	var foot_pinned: Array = [false, false]
	var foot_floor_y: Array = [0.0, 0.0]
	if not foot_lock.is_empty():
		for side in 2:
			var foot_idx := target_skeleton.find_bone(StringName((foot_lock["legs"] as Array)[side][2]))
			if foot_idx >= 0:
				foot_floor_y[side] = target_skeleton.get_bone_global_rest(foot_idx).origin.y
	for i in sample_count:
		var time: float = minf(i / RETARGET_SAMPLE_HZ, src_animation.length)

		for src_name: StringName in config.bone_map:
			var src_idx := src_skeleton.find_bone(src_name)
			if src_idx < 0 or not bone_tracks.has(src_name):
				continue
			var tracks: Dictionary = bone_tracks[src_name]
			var local_rot := src_skeleton.get_bone_rest(src_idx).basis.get_rotation_quaternion()
			if tracks.has("rot"):
				local_rot = src_animation.rotation_track_interpolate(tracks["rot"], time)
			src_skeleton.set_bone_pose_rotation(src_idx, local_rot)
			if tracks.has("pos"):
				src_skeleton.set_bone_pose_position(
						src_idx, src_animation.position_track_interpolate(tracks["pos"], time))

		var target_global: Dictionary = {}
		for src_name: StringName in config.bone_map:
			var target_name: StringName = config.bone_map[src_name]
			var target_idx := target_skeleton.find_bone(target_name)
			var src_idx := src_skeleton.find_bone(src_name)
			if target_idx < 0 or src_idx < 0 or not bone_tracks.has(src_name):
				continue
			var local := _humanoid_retarget_local_pose(
					src_skeleton, src_idx, target_skeleton, target_idx, position_scale)
			local.basis = Basis(local.basis.get_rotation_quaternion())
			var parent_idx := target_skeleton.get_bone_parent(target_idx)
			var parent_global := Transform3D()
			if parent_idx >= 0:
				parent_global = target_global.get(
						parent_idx, target_skeleton.get_bone_global_rest(parent_idx))
			target_global[target_idx] = parent_global * local
			target_skeleton.set_bone_pose_rotation(target_idx, local.basis.get_rotation_quaternion())
			target_skeleton.set_bone_pose_position(target_idx, local.origin)
			if out_rot_track.has(target_name):
				anim.track_insert_key(out_rot_track[target_name], time, local.basis.get_rotation_quaternion())
			if target_name == config.hips_target and out_pos_track >= 0:
				anim.track_insert_key(out_pos_track, time, local.origin)
		if match_arm_positions or arm_rest_differs:
			_match_arm_skeleton_positions(anim, src_skeleton, target_skeleton, target_global,
					out_rot_track, source_to_target_facing, arm_position_scale, arm_config)
		if arm_rest_differs:
			_retarget_fingers(anim, src_skeleton, target_skeleton, arm_config, out_rot_track)
		# hip_axis: [source left hip, source right hip, target left upleg, target right upleg]. The facing difference is then
		# measured from those two axes on this frame (the rest poses of a GVHMR clip carry the first frame's turn), and the
		# hips' travel is turned by the same yaw so the character moves the way its body is facing.
		var frame_turn := source_to_target_facing
		if hip_axis.size() == 4:
			var sl := src_skeleton.find_bone(StringName(hip_axis[0]))
			var sr := src_skeleton.find_bone(StringName(hip_axis[1]))
			var tl := target_skeleton.find_bone(StringName(hip_axis[2]))
			var tr := target_skeleton.find_bone(StringName(hip_axis[3]))
			if sl >= 0 and sr >= 0 and tl >= 0 and tr >= 0:
				var src_axis := _manual_global_pose(src_skeleton, sr).origin - _manual_global_pose(src_skeleton, sl).origin
				var dst_axis := (_manual_global_pose(target_skeleton, tr).origin
						- _manual_global_pose(target_skeleton, tl).origin)
				frame_turn = Basis(Vector3.UP, Vector3(src_axis.x, 0.0, src_axis.z).signed_angle_to(
						Vector3(dst_axis.x, 0.0, dst_axis.z), Vector3.UP))
				if out_pos_track >= 0:
					var key := anim.track_get_key_count(out_pos_track) - 1
					var rest_origin := target_skeleton.get_bone_rest(target_hips).origin
					var moved: Vector3 = anim.track_get_key_value(out_pos_track, key) - rest_origin
					var turned: Vector3 = frame_turn * Vector3(moved.x, 0.0, moved.z)
					anim.track_set_key_value(out_pos_track, key,
							rest_origin + Vector3(turned.x, moved.y, turned.z))
		# direction_chains: [source from bone, source to bone, target bone] in parent-first order - the target bone is
		# aimed along the source's world direction (turned by the facing difference), which removes the drift that
		# copying rotations between two different rest poses leaves along a limb (GVHMR's SMPL-X onto a Mixamo rig)
		for chain: Array in direction_chains:
			if chain[0] == "twist":
				_twist_bone_to_axis(anim, src_skeleton, target_skeleton, target_global, out_rot_track,
						chain, frame_turn)
				continue
			var from_idx := src_skeleton.find_bone(StringName(chain[0]))
			var to_idx := src_skeleton.find_bone(StringName(chain[1]))
			var bone_idx := target_skeleton.find_bone(StringName(chain[2]))
			if from_idx < 0 or to_idx < 0 or bone_idx < 0:
				continue
			var direction := (_manual_global_pose(src_skeleton, to_idx).origin
					- _manual_global_pose(src_skeleton, from_idx).origin).normalized()
			var child_idx := -1 # (an optional fourth entry names the child the direction runs to: Hips has legs too)
			if chain.size() > 3:
				child_idx = target_skeleton.find_bone(StringName(chain[3]))
			var aimed := frame_turn * direction
			if chain.size() > 4: # (a fifth entry: the most the bone may swing from its rest direction, in degrees: a collar the video model raised with the arms folds the neck into the shoulders; the arms are aimed afterwards in the world, so they keep their direction)
				aimed = _limit_from_rest(target_skeleton, target_global, bone_idx, child_idx, aimed, deg_to_rad(float(chain[4])))
			_aim_bone_at_direction(anim, target_skeleton, target_global, out_rot_track,
					bone_idx, aimed, child_idx)
		if not foot_lock.is_empty():
			_lock_planted_feet(anim, target_skeleton, target_global, out_rot_track, foot_lock, time,
					foot_pins, foot_pinned, foot_floor_y)
	return anim


## The config with every arm chain's "source_forearm" filled in (the parent of the source hand) where it is missing: the action-clip configs leave it out, which
## switches the arm matching off, and the matching is what a clip needs on a body whose arms rest in another pose.
static func _with_source_forearms(src_skeleton: Skeleton3D, config: BoneMapConfig) -> BoneMapConfig:
	var copy := BoneMapConfig.new()
	copy.bone_map = config.bone_map
	copy.hips_source = config.hips_source
	copy.hips_target = config.hips_target
	copy.head_source = config.head_source
	copy.head_target = config.head_target
	copy.shoulder_l_source = config.shoulder_l_source
	copy.shoulder_l_target = config.shoulder_l_target
	copy.shoulder_r_source = config.shoulder_r_source
	copy.shoulder_r_target = config.shoulder_r_target
	for chain: Dictionary in config.arm_chains:
		var filled := chain.duplicate()
		if not filled.has("source_forearm"):
			var hand := src_skeleton.find_bone(StringName(chain["source_hand"]))
			var parent := src_skeleton.get_bone_parent(hand) if hand >= 0 else -1
			if parent >= 0:
				filled["source_forearm"] = String(src_skeleton.get_bone_name(parent))
		copy.arm_chains.append(filled)
	return copy


const FINGER_NAMES: PackedStringArray = ["Thumb", "Index", "Middle", "Ring", "Pinky"]


## The hand's own frame from its bones (not from the bones' rolls, which differ between rigs): y from the wrist to the middle finger's root, x across the hand
## (index to pinky root), z their cross. The same rule on both rigs, so a vector in one hand's frame is the same vector in the other's.
static func _hand_frame(skeleton: Skeleton3D, hand: StringName, finger_prefix: String) -> Basis:
	var wrist := skeleton.find_bone(hand)
	var middle := skeleton.find_bone(StringName(finger_prefix + "Middle1"))
	var index := skeleton.find_bone(StringName(finger_prefix + "Index1"))
	var pinky := skeleton.find_bone(StringName(finger_prefix + "Pinky1"))
	if wrist < 0 or middle < 0 or index < 0 or pinky < 0:
		return Basis.IDENTITY
	var along := (skeleton.get_bone_global_rest(middle).origin - skeleton.get_bone_global_rest(wrist).origin).normalized()
	var across := skeleton.get_bone_global_rest(pinky).origin - skeleton.get_bone_global_rest(index).origin
	across = (across - along * along.dot(across)).normalized()
	return Basis(across, along, across.cross(along).normalized())


## The fingers' curl and spread carried over through the hand's own frame: a finger bone's rotation relative to the hand, beyond its rest, is taken in the source
## hand's frame and put into the target hand's frame. Copying the bones' local rotations through the rest poses turned a curl into a twist along the finger
## when the two hands rest in other poses (a T-pose clip's curl on an A-pose hand).
static func _retarget_fingers(anim: Animation, src_skel: Skeleton3D, target_skel: Skeleton3D, config: BoneMapConfig, out_rot_track: Dictionary) -> void:
	var reverse: Dictionary = {}
	for source_name: StringName in config.bone_map:
		reverse[config.bone_map[source_name]] = source_name
	for chain: Dictionary in config.arm_chains:
		var target_hand := StringName(chain["target_hand"])
		var source_hand := StringName(chain["source_hand"])
		var source_prefix := String(source_hand)
		var target_prefix := String(target_hand)
		var src_hand_idx := src_skel.find_bone(source_hand)
		var target_hand_idx := target_skel.find_bone(target_hand)
		if src_hand_idx < 0 or target_hand_idx < 0:
			continue
		var src_frame := _hand_frame(src_skel, source_hand, source_prefix)
		var target_frame := _hand_frame(target_skel, target_hand, target_prefix)
		var src_hand_rest := src_skel.get_bone_global_rest(src_hand_idx).basis
		var target_hand_rest := target_skel.get_bone_global_rest(target_hand_idx).basis
		# source hand-local vector -> target hand-local vector
		var to_target := (target_hand_rest.inverse() * target_frame) * (src_hand_rest.inverse() * src_frame).inverse()
		var src_hand_pose := _manual_global_pose(src_skel, src_hand_idx).basis
		for finger: String in FINGER_NAMES:
			var parent_in_hand := Basis.IDENTITY # (the previous joint's rotation relative to the hand, in the target)
			for joint in range(1, 4):
				var target_name := StringName("%s%s%d" % [target_prefix, finger, joint])
				if not reverse.has(target_name) or not out_rot_track.has(target_name):
					break
				var src_idx := src_skel.find_bone(reverse[target_name])
				var target_idx := target_skel.find_bone(target_name)
				if src_idx < 0 or target_idx < 0:
					break
				var src_in_hand := src_hand_pose.inverse() * _manual_global_pose(src_skel, src_idx).basis
				var src_rest_in_hand := src_hand_rest.inverse() * src_skel.get_bone_global_rest(src_idx).basis
				var curl := src_in_hand * src_rest_in_hand.inverse()
				var target_rest_in_hand := target_hand_rest.inverse() * target_skel.get_bone_global_rest(target_idx).basis
				var target_in_hand := (to_target * curl * to_target.inverse()) * target_rest_in_hand
				var local := parent_in_hand.inverse() * target_in_hand
				var track: int = out_rot_track[target_name]
				anim.track_set_key_value(track, anim.track_get_key_count(track) - 1, Basis(local.get_rotation_quaternion()).get_rotation_quaternion())
				parent_in_hand = target_in_hand


## True when an arm's rest direction (shoulder to hand, in the skeleton's own space) differs between the two rigs by more than ARM_REST_GAP.
static func _arm_rest_differs(src_skeleton: Skeleton3D, target_skeleton: Skeleton3D, config: BoneMapConfig) -> bool:
	for chain: Dictionary in config.arm_chains:
		var side_left: bool = String(chain["target_shoulder"]).contains("Left")
		var src_shoulder := src_skeleton.find_bone(config.shoulder_l_source if side_left else config.shoulder_r_source)
		var src_hand := src_skeleton.find_bone(StringName(chain["source_hand"]))
		var target_shoulder := target_skeleton.find_bone(StringName(chain["target_shoulder"]))
		var target_hand := target_skeleton.find_bone(StringName(chain["target_hand"]))
		if src_shoulder < 0 or src_hand < 0 or target_shoulder < 0 or target_hand < 0:
			continue
		var src_dir := (src_skeleton.get_bone_global_rest(src_hand).origin - src_skeleton.get_bone_global_rest(src_shoulder).origin).normalized()
		var target_dir := (target_skeleton.get_bone_global_rest(target_hand).origin - target_skeleton.get_bone_global_rest(target_shoulder).origin).normalized()
		if src_dir.angle_to(target_dir) > ARM_REST_GAP:
			return true
	return false


## Retargets a clip meant to be layered as an ADDITIVE (delta-from-rest-pose)
## animation - e.g. ALS's own idle secondary-motion sway, ALS_N_SecondaryMotion,
## which is authored as small deviations from rest, not absolute poses. Using
## retarget_clip() (full rotation transfer) on such a clip produces nonsense:
## confirmed on ALS_N_SecondaryMotion, where the arm bones retargeted via
## retarget_clip() reached 78 degrees - clearly wrong for what's meant to be a
## subtle sway, because retarget_clip() treats every sampled rotation as an
## absolute character pose, exactly as intended for a normal (non-additive)
## clip, but wrong for a clip whose values are only meaningful as deltas.
##
## Per bone per frame: computes the source's rotation delta from ITS OWN rest
## pose in source-bone-local space, converts that delta into target-bone-local
## space using the same parent/rest basis change _humanoid_retarget_local_pose()
## applies to full poses (just without the position/rest-origin component,
## since an additive track only ever carries rotation), and writes the
## resulting small delta as the output key. No position track, no arm IK
## correction (both are meaningless for a pure rotation delta) - the result is
## meant to be combined with a base/absolute clip via an AnimationNodeAdd2 at
## runtime, not played on its own.
##
## KNOWN BROKEN for a real chunk of bones, do not wire this into a running
## character yet. The pre_basis/post_basis conjugation copied from the
## absolute-pose formula is only guaranteed to preserve "zero delta in ->
## zero delta out" when src_rest_basis == target_rest_basis for a bone -
## false in general (two rigs' rest-pose local axis conventions commonly
## differ per bone, which is exactly what retargeting has to correct for).
## Confirmed both ways on ALS_N_SecondaryMotion retargeted onto Y Bot: Hips
## (zero authored motion) produced a flat, constant 90-degree output at
## every frame - the "unanimated bone with a static conversion-mismatch
## offset" bug this function's caller now filters out entirely (see
## ROTATION_STATIC_THRESHOLD_DEG below). But bones WITH real authored motion
## are equally exposed and NOT filtered: RightShoulder reached 183 degrees,
## RightUpLeg 183 degrees, LeftUpLeg 174 degrees, several finger bones 60-94
## degrees - the filter only catches the zero-motion case, not "real motion
## processed through the same flawed conjugation." A correct fix needs the
## delta re-expressed via each bone's own rest-orientation SIMILARITY
## transform (target_rest_basis * src_rest_basis.inverse(), or equivalent -
## not this function's borrowed pre/post-basis pair, which is valid for
## absolute poses but not proven delta-preserving), then re-verified the
## same way (does a genuinely near-zero source delta stay near-zero after
## conversion, for every bone, not just the one checked). Not attempted here
## given the risk of shipping something subtly wrong again.
static func retarget_additive_clip(src_skeleton: Skeleton3D, src_animation: Animation,
		target_skeleton: Skeleton3D, config: BoneMapConfig, force_loop: bool = false) -> Animation:
	var bone_tracks: Dictionary = {}
	for t in src_animation.get_track_count():
		if src_animation.track_get_type(t) != Animation.TYPE_ROTATION_3D:
			continue
		var path := src_animation.track_get_path(t)
		if path.get_subname_count() == 0:
			continue
		bone_tracks[StringName(path.get_subname(0))] = t

	var anim := Animation.new()
	anim.length = src_animation.length
	anim.loop_mode = Animation.LOOP_LINEAR if force_loop else src_animation.loop_mode

	# A bone with NO real authored motion in the source clip (delta ~= identity
	# at every frame) still produces a nonzero, CONSTANT output delta if the
	# two skeletons' rest-pose local axis conventions differ for that bone -
	# confirmed on Hips: a flat, unmoving 90-degree delta across the entire
	# clip, purely from pre_basis/post_basis not composing back to identity
	# when delta_basis IS identity (a real bug in the pre/post-basis
	# conversion below for that case, not authored motion). Rather than
	# rederive the conversion to be provably delta-preserving in general
	# (unverified risk), skip any bone whose source track never actually
	# deviates from rest beyond ROTATION_STATIC_THRESHOLD_DEG - sidesteps the
	# bug outright for unanimated bones without needing to trust the
	# conversion math for a case it demonstrably gets wrong.
	const ROTATION_STATIC_THRESHOLD_DEG := 1.0
	var out_rot_track: Dictionary = {}
	for src_name: StringName in config.bone_map:
		var target_name: StringName = config.bone_map[src_name]
		if (not bone_tracks.has(src_name) or target_skeleton.find_bone(target_name) < 0
				or src_skeleton.find_bone(src_name) < 0):
			continue
		var src_idx := src_skeleton.find_bone(src_name)
		var src_rest_rot := src_skeleton.get_bone_rest(src_idx).basis.get_rotation_quaternion()
		var has_real_motion := false
		var probe_count := int(ceil(src_animation.length * RETARGET_SAMPLE_HZ)) + 1
		for p in probe_count:
			var probe_time: float = minf(p / RETARGET_SAMPLE_HZ, src_animation.length)
			var probe_rot: Quaternion = src_animation.rotation_track_interpolate(
					bone_tracks[src_name], probe_time)
			if rad_to_deg((src_rest_rot.inverse() * probe_rot).get_angle()) > ROTATION_STATIC_THRESHOLD_DEG:
				has_real_motion = true
				break
		if not has_real_motion:
			continue
		var track := anim.add_track(Animation.TYPE_ROTATION_3D)
		anim.track_set_path(track, NodePath(String(target_skeleton.name) + ":" + String(target_name)))
		out_rot_track[target_name] = track

	var sample_count := int(ceil(src_animation.length * RETARGET_SAMPLE_HZ)) + 1
	for i in sample_count:
		var time: float = minf(i / RETARGET_SAMPLE_HZ, src_animation.length)
		for src_name: StringName in config.bone_map:
			if not out_rot_track.has(config.bone_map[src_name]):
				continue
			var target_name: StringName = config.bone_map[src_name]
			var src_idx := src_skeleton.find_bone(src_name)
			var target_idx := target_skeleton.find_bone(target_name)
			var src_rest_rot := src_skeleton.get_bone_rest(src_idx).basis.get_rotation_quaternion()
			var src_pose_rot: Quaternion = src_animation.rotation_track_interpolate(
					bone_tracks[src_name], time)
			var delta_basis := Basis(src_rest_rot.inverse() * src_pose_rot)

			var src_parent := src_skeleton.get_bone_parent(src_idx)
			var target_parent := target_skeleton.get_bone_parent(target_idx)
			var src_parent_rest_basis := (
					Basis.IDENTITY if src_parent < 0
					else src_skeleton.get_bone_global_rest(src_parent).basis)
			var target_parent_rest_basis := (
					Basis.IDENTITY if target_parent < 0
					else target_skeleton.get_bone_global_rest(target_parent).basis)
			var src_rest_basis := src_skeleton.get_bone_rest(src_idx).basis
			var target_rest_basis := target_skeleton.get_bone_rest(target_idx).basis
			# Same pre/post basis-change shape as _humanoid_retarget_local_pose(),
			# applied to a pure rotation delta instead of a full pose - no
			# position/rest-origin term, additive tracks carry rotation only.
			var pre_basis := target_parent_rest_basis.inverse() * src_parent_rest_basis
			var post_basis := (src_rest_basis.inverse() * src_parent_rest_basis.inverse()
					* target_parent_rest_basis * target_rest_basis)
			var target_delta := (pre_basis * delta_basis * post_basis).get_rotation_quaternion()
			anim.track_insert_key(out_rot_track[target_name], time, target_delta)
	return anim


## Removes a one-shot settling intro from selected tracks when that motion is
## reused as a loop. The clip end becomes the start and eases back into the
## authored motion, without changing unrelated upper-body tracks.
static func smooth_idle_leg_loop(animation: Animation,
		target_humanoid_map: Dictionary, blend_time: float = 0.35) -> void:
	var selected := {}
	for role: StringName in [
			&"LeftUpLeg", &"LeftLeg", &"LeftFoot",
			&"RightUpLeg", &"RightLeg", &"RightFoot"]:
		selected[StringName(target_humanoid_map.get(role, role))] = true
	for track in animation.get_track_count():
		if animation.track_get_type(track) != Animation.TYPE_ROTATION_3D:
			continue
		var path := animation.track_get_path(track)
		if path.get_subname_count() == 0 or not selected.has(StringName(path.get_subname(0))):
			continue
		var key_count := animation.track_get_key_count(track)
		if key_count < 2:
			continue
		var end_rotation: Quaternion = animation.track_get_key_value(track, key_count - 1)
		for key in key_count:
			var key_time := animation.track_get_key_time(track, key)
			if key_time > blend_time:
				break
			var authored: Quaternion = animation.track_get_key_value(track, key)
			var linear_weight := clampf(key_time / blend_time, 0.0, 1.0)
			var weight := smoothstep(0.0, 1.0, linear_weight)
			animation.track_set_key_value(track, key, end_rotation.slerp(authored, weight))


## A CharacterBody already owns world translation. Imported locomotion often
## also translates Hips across one cycle, making the mesh drift away from its
## controller/camera and snap back at the loop. Remove only accumulated X/Z
## travel; retain vertical bob and cyclic stride offsets.
static func make_clip_in_place(animation: Animation) -> void:
	for track_index in animation.get_track_count():
		if animation.track_get_type(track_index) != Animation.TYPE_POSITION_3D:
			continue
		var key_count := animation.track_get_key_count(track_index)
		if key_count < 2 or animation.length <= 0.0:
			return
		var first := animation.track_get_key_value(track_index, 0) as Vector3
		var last := animation.track_get_key_value(track_index, key_count - 1) as Vector3
		var travel := Vector3(last.x - first.x, 0.0, last.z - first.z)
		for key_index in key_count:
			var progress := animation.track_get_key_time(track_index, key_index) / animation.length
			var value := animation.track_get_key_value(track_index, key_index) as Vector3
			animation.track_set_key_value(track_index, key_index, value - travel * progress)
		return


## Imported directional clips may be authored with the whole actor facing the
## travel direction. Controller-driven strafing must keep the character facing
## the camera, so remove that constant horizontal offset while retaining the
## clip's pelvis lean and animated twist.
static func align_clip_facing(animation: Animation, reference: Animation,
		target_skeleton: Skeleton3D) -> void:
	var hips_path := _position_track_path(animation)
	var track := _rotation_track_for_path(animation, hips_path)
	var reference_track := _rotation_track_for_path(reference, _position_track_path(reference))
	if track < 0 or reference_track < 0:
		return
	var hips_idx := target_skeleton.find_bone(StringName(hips_path.get_subname(0)))
	if hips_idx < 0:
		return
	var parent_basis := Basis.IDENTITY
	var parent_idx := target_skeleton.get_bone_parent(hips_idx)
	if parent_idx >= 0:
		parent_basis = target_skeleton.get_bone_global_rest(parent_idx).basis
	var first := animation.track_get_key_value(track, 0) as Quaternion
	var reference_first := reference.track_get_key_value(reference_track, 0) as Quaternion
	var facing_axis := _best_horizontal_axis(parent_basis * Basis(reference_first))
	var from := (parent_basis * Basis(first))[facing_axis]
	var to := (parent_basis * Basis(reference_first))[facing_axis]
	from.y = 0.0
	to.y = 0.0
	if from.length_squared() < 0.000001 or to.length_squared() < 0.000001:
		return
	var correction_world := Basis(Vector3.UP,
			from.normalized().signed_angle_to(to.normalized(), Vector3.UP))
	var correction_local := parent_basis.inverse() * correction_world * parent_basis
	for key in animation.track_get_key_count(track):
		var rotation := animation.track_get_key_value(track, key) as Quaternion
		animation.track_set_key_value(track, key,
				(correction_local * Basis(rotation)).get_rotation_quaternion())


static func horizontal_facing_delta(animation: Animation, reference: Animation,
		target_skeleton: Skeleton3D) -> float:
	var hips_path := _position_track_path(animation)
	var track := _rotation_track_for_path(animation, hips_path)
	var reference_track := _rotation_track_for_path(reference, _position_track_path(reference))
	if track < 0 or reference_track < 0:
		return INF
	var hips_idx := target_skeleton.find_bone(StringName(hips_path.get_subname(0)))
	if hips_idx < 0:
		return INF
	var parent_basis := Basis.IDENTITY
	var parent_idx := target_skeleton.get_bone_parent(hips_idx)
	if parent_idx >= 0:
		parent_basis = target_skeleton.get_bone_global_rest(parent_idx).basis
	var basis := parent_basis * Basis(animation.track_get_key_value(track, 0) as Quaternion)
	var reference_basis := parent_basis * Basis(
			reference.track_get_key_value(reference_track, 0) as Quaternion)
	var axis := _best_horizontal_axis(reference_basis)
	var from := basis[axis]
	var to := reference_basis[axis]
	from.y = 0.0
	to.y = 0.0
	if from.length_squared() < 0.000001 or to.length_squared() < 0.000001:
		return INF
	return absf(from.normalized().signed_angle_to(to.normalized(), Vector3.UP))


static func _position_track_path(animation: Animation) -> NodePath:
	for track in animation.get_track_count():
		if animation.track_get_type(track) == Animation.TYPE_POSITION_3D:
			return animation.track_get_path(track)
	return NodePath()


static func _rotation_track_for_path(animation: Animation, path: NodePath) -> int:
	for track in animation.get_track_count():
		if (animation.track_get_type(track) == Animation.TYPE_ROTATION_3D
				and animation.track_get_path(track) == path):
			return track
	return -1


static func _best_horizontal_axis(basis: Basis) -> int:
	var result := 0
	var best_length := 0.0
	for axis in 3:
		var candidate := basis[axis]
		candidate.y = 0.0
		if candidate.length_squared() > best_length:
			best_length = candidate.length_squared()
			result = axis
	return result


static func _humanoid_retarget_local_pose(src_skel: Skeleton3D, src_idx: int,
		target_skel: Skeleton3D, target_idx: int, position_scale: float) -> Transform3D:
	var src_parent_rest := Transform3D()
	var src_parent := src_skel.get_bone_parent(src_idx)
	if src_parent >= 0:
		src_parent_rest = src_skel.get_bone_global_rest(src_parent)
	var target_parent_rest := Transform3D()
	var target_parent := target_skel.get_bone_parent(target_idx)
	if target_parent >= 0:
		target_parent_rest = target_skel.get_bone_global_rest(target_parent)
	var src_rest := src_skel.get_bone_rest(src_idx)
	var target_rest := target_skel.get_bone_rest(target_idx)
	var src_pose := src_skel.get_bone_pose(src_idx)
	var pre_basis := target_parent_rest.basis.inverse() * src_parent_rest.basis
	var post_basis := (src_rest.basis.inverse() * src_parent_rest.basis.inverse()
			* target_parent_rest.basis * target_rest.basis)
	var origin := (pre_basis * ((src_pose.origin - src_rest.origin) * position_scale)
			+ target_rest.origin)
	return Transform3D(pre_basis * src_pose.basis * post_basis, origin)


## Solves only the true 2-bone shoulder-elbow-wrist chain (target_arm ->
## target_forearm -> target_hand); the clavicle/target_shoulder bone keeps
## whatever rotation the earlier per-bone rotation-transfer pass gave it
## (its own motion is subtle enough that this is a non-issue) rather than
## being pulled into the reach solve, since an un-anchored 3-segment chain
## has no fixed root to solve a 2-bone IK against.
##
## The desired elbow position (derived from the SOURCE skeleton's own actual
## elbow, transformed the same way as the wrist target) is used as the
## pole/bend-plane reference for an analytic 2-bone IK - this is the fix for
## "weird bent arm" poses: the previous implementation solved the chain with
## plain FABRIK and no bend-direction constraint at all, so a 3-joint FABRIK
## solve has an inherent free rotational DOF (the elbow can swing to any
## angle around the shoulder-to-wrist axis while still satisfying both bone
## lengths) that FABRIK resolves arbitrarily based on the chain's current
## (previous frame's rotation-transfer) pose - this is fine when source and
## target skeletons share a similar rest pose (e.g. the Mixamo-to-Mixamo
## retarget humanoid_actor.gd uses, where the ambiguity happens not to be
## visually obvious) but breaks down visibly retargeting from the ALS/UE
## Mannequin's T-pose onto a Mixamo A-pose rig - confirmed by user report of
## bent-elbow artifacts specific to that source/target pairing.
static func _match_arm_skeleton_positions(anim: Animation, src_skel: Skeleton3D,
		target_skel: Skeleton3D, target_global: Dictionary, out_rot_track: Dictionary,
		direction_map: Basis, position_scale: float, config: BoneMapConfig) -> void:
	var source_hips := _manual_global_pose(src_skel, src_skel.find_bone(config.hips_source)).origin
	var target_hips := _manual_global_pose(
			target_skel, target_skel.find_bone(config.hips_target)).origin
	for chain: Dictionary in config.arm_chains:
		var source_hand := src_skel.find_bone(StringName(chain["source_hand"]))
		var source_forearm := src_skel.find_bone(StringName(chain.get("source_forearm", "")))
		var arm_idx := target_skel.find_bone(StringName(chain["target_arm"]))
		var forearm_idx := target_skel.find_bone(StringName(chain["target_forearm"]))
		var hand_idx := target_skel.find_bone(StringName(chain["target_hand"]))
		if (source_hand < 0 or source_forearm < 0
				or arm_idx < 0 or forearm_idx < 0 or hand_idx < 0
				or not target_global.has(arm_idx) or not target_global.has(forearm_idx)
				or not target_global.has(hand_idx)):
			continue
		var shoulder_pos := _manual_global_pose(target_skel, arm_idx).origin
		var elbow_pos := _manual_global_pose(target_skel, forearm_idx).origin
		var wrist_pos := _manual_global_pose(target_skel, hand_idx).origin
		var upper_len := shoulder_pos.distance_to(elbow_pos)
		var lower_len := elbow_pos.distance_to(wrist_pos)
		var desired_wrist := target_hips + direction_map * (
				(_manual_global_pose(src_skel, source_hand).origin - source_hips) * position_scale)
		var desired_elbow := target_hips + direction_map * (
				(_manual_global_pose(src_skel, source_forearm).origin - source_hips) * position_scale)
		var solved := _solve_two_bone_ik(shoulder_pos, upper_len, lower_len, desired_wrist, desired_elbow)
		_aim_bone_at_direction(anim, target_skel, target_global, out_rot_track,
				arm_idx, (solved["elbow"] - shoulder_pos).normalized())
		_aim_bone_at_direction(anim, target_skel, target_global, out_rot_track,
				forearm_idx, (solved["wrist"] - solved["elbow"]).normalized())


## Standard analytic two-bone IK (law of cosines for the shoulder angle, a
## pole vector for the bend-plane direction) - unlike FABRIK, this has no
## free rotational DOF left unconstrained: the pole fixes exactly which way
## the elbow bends. Returns {"elbow": Vector3, "wrist": Vector3}.
static func _solve_two_bone_ik(shoulder: Vector3, upper_len: float, lower_len: float,
		target: Vector3, pole: Vector3) -> Dictionary:
	var to_target := target - shoulder
	var reach := to_target.length()
	var target_dir := to_target / reach if reach > 0.0001 else Vector3.FORWARD
	var clamped_reach := clampf(
			reach, absf(upper_len - lower_len) + 0.0001, upper_len + lower_len - 0.0001)
	var cos_shoulder := clampf(
			(upper_len * upper_len + clamped_reach * clamped_reach - lower_len * lower_len)
			/ (2.0 * upper_len * clamped_reach), -1.0, 1.0)
	var shoulder_angle := acos(cos_shoulder)
	var pole_offset := pole - shoulder
	pole_offset -= target_dir * target_dir.dot(pole_offset)
	if pole_offset.length_squared() < 0.000001:
		pole_offset = target_dir.cross(Vector3.UP)
		if pole_offset.length_squared() < 0.000001:
			pole_offset = target_dir.cross(Vector3.RIGHT)
	var bend_axis := target_dir.cross(pole_offset.normalized())
	if bend_axis.length_squared() < 0.000001:
		bend_axis = Vector3.UP
	var elbow_dir := target_dir.rotated(bend_axis.normalized(), shoulder_angle)
	return {
		"elbow": shoulder + elbow_dir * upper_len,
		"wrist": shoulder + target_dir * clamped_reach,
	}


## foot_lock = {"planted": [[left, right] per frame, 1 = planted], "fps": the planted array's frame rate,
## "legs": [[left upleg, left leg, left foot], [right upleg, right leg, right foot]] (target bone names),
## "blend": frames to ease in and out}. While a foot is planted its ankle is held at the world spot it first touched
## (on the floor), solved with a two-bone leg IK; the foot keeps its own orientation. Stops the slide that the root
## translation's scale leaves between the retargeted feet and the floor.
static func _lock_planted_feet(anim: Animation, skel: Skeleton3D, target_global: Dictionary,
		out_rot_track: Dictionary, lock: Dictionary, time: float, pins: Array, pinned: Array,
		floor_y: Array) -> void:
	var planted: Array = lock["planted"]
	var frame := clampi(int(round(time * float(lock["fps"]))), 0, planted.size() - 1)
	var blend_frames: float = float(lock.get("blend", 3))
	for side in 2:
		var names: Array = (lock["legs"] as Array)[side]
		var thigh := skel.find_bone(StringName(names[0]))
		var shin := skel.find_bone(StringName(names[1]))
		var foot := skel.find_bone(StringName(names[2]))
		if thigh < 0 or shin < 0 or foot < 0:
			continue
		var on: bool = int((planted[frame] as Array)[side]) == 1
		if not on:
			pinned[side] = false
			continue
		var hip_pos := _manual_global_pose(skel, thigh).origin
		var knee_pos := _manual_global_pose(skel, shin).origin
		var ankle_pos := _manual_global_pose(skel, foot).origin
		if not pinned[side]:
			pinned[side] = true
			pins[side] = Vector3(ankle_pos.x, floor_y[side], ankle_pos.z)
		# ease in and out at the ends of a planted stretch
		var from_start := 0
		while frame - from_start - 1 >= 0 and int((planted[frame - from_start - 1] as Array)[side]) == 1 and from_start < blend_frames:
			from_start += 1
		var to_end := 0
		while frame + to_end + 1 < planted.size() and int((planted[frame + to_end + 1] as Array)[side]) == 1 and to_end < blend_frames:
			to_end += 1
		var weight := clampf(float(mini(from_start, to_end) + 1) / (blend_frames + 1.0), 0.0, 1.0)
		var desired: Vector3 = ankle_pos.lerp(pins[side], weight)
		var foot_basis_before := _manual_global_pose(skel, foot).basis
		var solved := _solve_two_bone_ik(hip_pos, hip_pos.distance_to(knee_pos), knee_pos.distance_to(ankle_pos),
				desired, knee_pos)
		_aim_bone_at_direction(anim, skel, target_global, out_rot_track, thigh,
				(solved["elbow"] - hip_pos).normalized(), shin)
		_aim_bone_at_direction(anim, skel, target_global, out_rot_track, shin,
				(solved["wrist"] - solved["elbow"]).normalized(), foot)
		# the foot keeps the orientation it had before the leg moved
		var parent_global := _manual_global_pose(skel, shin)
		var local_rotation := (parent_global.basis.inverse() * foot_basis_before).get_rotation_quaternion()
		skel.set_bone_pose_rotation(foot, local_rotation)
		target_global[foot] = _manual_global_pose(skel, foot)
		var foot_name := skel.get_bone_name(foot)
		if out_rot_track.has(foot_name):
			var track: int = out_rot_track[foot_name]
			anim.track_set_key_value(track, anim.track_get_key_count(track) - 1, local_rotation)


## A "twist" entry of direction_chains: ["twist", source bone A, source bone B, target bone A, target bone B,
## target bone to turn, its child]. Aiming a bone along a direction leaves its roll about that direction open (a
## chest that twists in a crouch); this rolls the target bone about its own axis (bone -> child) until the line from
## target A to target B, seen along that axis, points where the source's A -> B line does (turned by `turn`).
static func _twist_bone_to_axis(anim: Animation, src_skel: Skeleton3D, target_skel: Skeleton3D,
		target_global: Dictionary, out_rot_track: Dictionary, chain: Array, turn: Basis) -> void:
	var sa := src_skel.find_bone(StringName(chain[1]))
	var sb := src_skel.find_bone(StringName(chain[2]))
	var ta := target_skel.find_bone(StringName(chain[3]))
	var tb := target_skel.find_bone(StringName(chain[4]))
	var bone_idx := target_skel.find_bone(StringName(chain[5]))
	var child_idx := target_skel.find_bone(StringName(chain[6]))
	if sa < 0 or sb < 0 or ta < 0 or tb < 0 or bone_idx < 0 or child_idx < 0:
		return
	var bone_global := _manual_global_pose(target_skel, bone_idx)
	var axis := (_manual_global_pose(target_skel, child_idx).origin - bone_global.origin).normalized()
	var wanted: Vector3 = turn * (_manual_global_pose(src_skel, sb).origin - _manual_global_pose(src_skel, sa).origin)
	var current := _manual_global_pose(target_skel, tb).origin - _manual_global_pose(target_skel, ta).origin
	wanted -= axis * axis.dot(wanted)
	current -= axis * axis.dot(current)
	if wanted.length() < 0.0001 or current.length() < 0.0001:
		return
	var angle := current.signed_angle_to(wanted, axis)
	var parent_idx := target_skel.get_bone_parent(bone_idx)
	var parent_global := _manual_global_pose(target_skel, parent_idx) if parent_idx >= 0 else Transform3D()
	var local_rotation := (parent_global.basis.inverse() * (Basis(axis, angle) * bone_global.basis)).get_rotation_quaternion()
	target_skel.set_bone_pose_rotation(bone_idx, local_rotation)
	target_global[bone_idx] = _manual_global_pose(target_skel, bone_idx)
	var bone_name := target_skel.get_bone_name(bone_idx)
	if out_rot_track.has(bone_name):
		var track: int = out_rot_track[bone_name]
		anim.track_set_key_value(track, anim.track_get_key_count(track) - 1, local_rotation)


## `direction` held within `max_angle` of the bone's rest direction (rest pose carried by the parent's current pose).
static func _limit_from_rest(target_skel: Skeleton3D, target_global: Dictionary, bone_idx: int, explicit_child: int, direction: Vector3, max_angle: float) -> Vector3:
	var children := target_skel.get_bone_children(bone_idx)
	var child_idx: int = explicit_child if explicit_child >= 0 else (children[0] if not children.is_empty() else -1)
	var parent_idx := target_skel.get_bone_parent(bone_idx)
	if child_idx < 0 or parent_idx < 0:
		return direction
	var rest_local := target_skel.get_bone_rest(bone_idx).basis * target_skel.get_bone_rest(child_idx).origin.normalized()
	var rest_world := (_manual_global_pose(target_skel, parent_idx).basis * rest_local).normalized()
	var angle := rest_world.angle_to(direction)
	if angle <= max_angle or angle < 0.0001:
		return direction
	return rest_world.slerp(direction, max_angle / angle).normalized()


static func _aim_bone_at_direction(anim: Animation, target_skel: Skeleton3D,
		target_global: Dictionary, out_rot_track: Dictionary, bone_idx: int,
		desired_direction: Vector3, explicit_child: int = -1) -> void:
	var children := target_skel.get_bone_children(bone_idx)
	if children.is_empty():
		return
	var child_idx: int = explicit_child if explicit_child >= 0 else children[0]
	var parent_idx := target_skel.get_bone_parent(bone_idx)
	var parent_global := _manual_global_pose(target_skel, parent_idx)
	var bone_global := _manual_global_pose(target_skel, bone_idx)
	var child_global := _manual_global_pose(target_skel, child_idx)
	var current_direction := (child_global.origin - bone_global.origin).normalized()
	var desired_global_basis := _swing_between(
			current_direction, desired_direction) * bone_global.basis
	var local_rotation := (parent_global.basis.inverse()
			* desired_global_basis).get_rotation_quaternion()
	target_skel.set_bone_pose_rotation(bone_idx, local_rotation)
	target_global[bone_idx] = _manual_global_pose(target_skel, bone_idx)
	var bone_name := target_skel.get_bone_name(bone_idx)
	if out_rot_track.has(bone_name):
		var track: int = out_rot_track[bone_name]
		anim.track_set_key_value(track, anim.track_get_key_count(track) - 1, local_rotation)


static func _skeleton_height(
		skel: Skeleton3D, hips_name: StringName, head_name: StringName) -> float:
	var hips := skel.get_bone_global_rest(skel.find_bone(hips_name)).origin
	var head := skel.get_bone_global_rest(skel.find_bone(head_name)).origin
	return hips.distance_to(head)


static func _skeleton_rest_facing(skel: Skeleton3D, hips_name: StringName, head_name: StringName,
		left_shoulder_name: StringName, right_shoulder_name: StringName) -> Vector3:
	var hips := skel.get_bone_global_rest(skel.find_bone(hips_name)).origin
	var head := skel.get_bone_global_rest(skel.find_bone(head_name)).origin
	var left := skel.get_bone_global_rest(skel.find_bone(left_shoulder_name)).origin
	var right := skel.get_bone_global_rest(skel.find_bone(right_shoulder_name)).origin
	var across := (right - left).normalized()
	var up := (head - hips).normalized()
	var facing := across.cross(up)
	facing.y = 0.0
	return facing.normalized()


## Same manual-parent-walk technique as player_body.gd's _manual_global_pose -
## Skeleton3D.get_bone_global_pose()'s cache only refreshes on the engine's
## own per-frame update, which never runs while baking offline in a static
## call like this.
static func _manual_global_pose(skel: Skeleton3D, idx: int) -> Transform3D:
	var t := skel.get_bone_pose(idx)
	var parent := skel.get_bone_parent(idx)
	while parent >= 0:
		t = skel.get_bone_pose(parent) * t
		parent = skel.get_bone_parent(parent)
	return t


static func _swing_between(from: Vector3, to: Vector3) -> Basis:
	var axis := from.cross(to)
	var len := axis.length()
	if len < 0.0001:
		if from.dot(to) > 0.0:
			return Basis.IDENTITY
		var perp := from.cross(Vector3.UP)
		if perp.length() < 0.0001:
			perp = from.cross(Vector3.RIGHT)
		return Basis(perp.normalized(), PI)
	return Basis(axis / len, from.angle_to(to))

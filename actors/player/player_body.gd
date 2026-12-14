class_name PlayerBody
extends Node3D
## First-person body: the MotusMan mesh attached under the player so you see
## your own torso/legs and cast a shadow. The scene this script sits on is the
## aim-idle clip FBX, but gameplay locomotion is retargeted from UAL onto its
## skeleton. Native MotusMan clips remain loaded as debug references.

signal action_finished(animation_name: StringName)
signal action_contact(animation_name: StringName)
## Emitted after swap_character() rebuilds around a new skeleton - anything that cached a bone
## index or the skeleton reference itself needs this to recompute rather than keep pointing stale.
signal character_changed
const CLIP_DIR := "res://assets/models/pistol_starter/Animation/In-Place/"
const CLIPS := {
	&"relaxed_idle": "W1_Stand_Relaxed_Idle_IPC",
	&"aim_idle": "W1_Stand_Aim_Idle_IPC",
	&"walk": "W1_Walk_Aim_F_Loop_IPC",
	&"jog": "W1_Jog_Aim_F_Loop_IPC",
	&"crouch_idle": "W1_Crouch_Aim_Idle_IPC",
	&"crouch_walk": "W1_CrouchWalk_Aim_F_Loop_IPC",
}
## Reapplies diffuse for MotusMan FBX models with broken baked texture paths.
const SKIN_TEXTURE := "res://assets/models/pistol_starter/MotusMan/sourceimages/MCG_diff.jpg"
const MOTUSMAN_MODEL_DIR := "res://assets/models/pistol_starter/"
const FLASHLIGHT_MODEL := preload("res://assets/models/flashlight/flashlight.glb")
const HAND_GRIP_MODIFIER := preload("res://actors/player/player_hand_grip_modifier.gd")
const FOOT_IK_V2_INSTALL := preload("res://actors/player/foot_ik_v2/foot_ik_v2_install.gd")
const SKELETON_VISUALIZER := preload("res://actors/player/player_skeleton_debug_visualizer.gd")
const FLASHLIGHT_HAND := &"RightHand"
const FLASHLIGHT_MODEL_SCALE := 0.12
const FLASHLIGHT_GRIP_POSE_PATH := "res://actors/player/flashlight_grip_pose.json"

## pistol_starter only ships aim-pose locomotion. These unarmed gameplay
## states come from the CC0 Universal Animation Library instead (Unreal
## Mannequin-style rig, own bone names, own mesh - not used, just animation),
## retargeted onto MotusMan at startup. Dictionary keys are the local gameplay
## names and values are the raw UAL clip names.
const UAL_PATH := "res://assets/models/universal_animation_library/UAL1_Standard.glb"
const UAL2_PATH := "res://assets/models/universal_animation_library_2/UAL2_Standard.glb"
const UAL_GAMEPLAY_CLIPS: Dictionary = {
	&"unarmed_idle": &"Idle",
	&"unarmed_walk": &"Walk",
	&"unarmed_sprint": &"Sprint",
	&"unarmed_crouch_idle": &"Crouch_Idle",
	&"unarmed_crouch_walk": &"Crouch_Fwd",
	&"unarmed_jump_start": &"Jump_Start",
	&"unarmed_jump": &"Jump",
	&"unarmed_jump_land": &"Jump_Land",
	&"unarmed_roll": &"Roll",
	&"unarmed_punch_jab": &"Punch_Jab",
	&"unarmed_punch_cross": &"Punch_Cross",
	&"weapon_sword_attack": &"Sword_Attack",
	&"unarmed_interact": &"Interact",
	&"unarmed_pickup": &"PickUp_Table",
}
## A TRIAL: clips of the Unreal "Free Animation Library" pack (converted by tools/uasset_anim) in place of the Universal Animation Library's for these gameplay clips.
## false puts the UAL clips back. The jump has no start clip in the pack: its in-place jump plays as the start, its fall loop as the air loop; the landing stays UAL's.
const USE_UNREAL_CLIPS := false
const UNREAL_CLIP_DIR := "res://assets/animations/unreal/"
const UNREAL_GAMEPLAY_CLIPS: Dictionary = {
	&"unarmed_idle": &"anim_Idle",
	&"unarmed_crouch_idle": &"anim_Crouch_Idle",
	&"unarmed_crouch_walk": &"anim_Crouch_Fwd_Loop",
	&"unarmed_jump_start": &"anim_InPlace_Jump_L",
	&"unarmed_jump": &"anim_FallLoop_01_L",
	&"unarmed_roll": &"anim_LandRoll_R",
}
const IN_PLACE_EXTRA_CLIPS: Array[StringName] = [&"OverhandThrow", &"Melee_Hook"] ## extra clips whose horizontal hips travel is taken out when they are loaded (see ensure_clip)
const UAL2_GAMEPLAY_CLIPS: Dictionary = {
	&"unarmed_torch_idle": &"Idle_Lantern",
}
const UAL_LOOPING_GAMEPLAY_CLIPS: PackedStringArray = [
	"unarmed_idle", "unarmed_walk", "unarmed_sprint",
	"unarmed_crouch_idle", "unarmed_crouch_walk", "unarmed_jump",
	"unarmed_torch_idle",
]
## UAL1_Standard.glb raw clips for debug menu (retargeted on demand).
const UAL_EXTRA_CLIPS: PackedStringArray = [
	"A_TPose", "Idle", "Idle_Talking", "Idle_Torch", "Walk_Formal", "Jog_Fwd", "Sprint",
	"Crouch_Idle", "Crouch_Fwd", "Jump", "Jump_Start", "Jump_Land", "Roll",
	"Pistol_Idle", "Pistol_Aim_Down", "Pistol_Aim_Neutral", "Pistol_Aim_Up",
	"Pistol_Reload", "Pistol_Shoot", "Punch_Jab", "Punch_Cross", "Hit_Chest", "Hit_Head",
	"Sword_Idle", "Sword_Attack", "Spell_Simple_Idle", "Spell_Simple_Enter",
	"Spell_Simple_Exit", "Spell_Simple_Shoot", "Interact", "PickUp_Table", "Push",
	"Fixing_Kneeling", "Sitting_Enter", "Sitting_Idle", "Sitting_Talking", "Sitting_Exit",
	"Driving", "Swim_Idle", "Swim_Fwd", "Dance", "Death01",
]
## UAL2 debug clips (retargeted on demand).
const UAL2_EXTRA_CLIPS: PackedStringArray = [
	"Chest_Open", "ClimbUp_1m", "Consume", "Farm_Harvest", "Farm_PlantSeed",
	"Farm_Watering", "Hit_Knockback", "Idle_FoldArms", "Idle_Lantern", "Idle_No",
	"Idle_Rail", "Idle_Rail_Call", "Idle_Shield", "Idle_Shield_Break",
	"Idle_TalkingPhone", "LayToIdle", "Melee_Hook", "Melee_Hook_Rec",
	"NinjaJump_Idle", "NinjaJump_Land", "NinjaJump_Start", "OverhandThrow",
	"Shield_Dash", "Shield_OneShot", "Slide", "Slide_Exit", "Slide_Start",
	"Sword_Block", "Sword_Dash", "Sword_Heavy_Combo", "Sword_Regular_A",
	"Sword_Regular_A_Rec", "Sword_Regular_B", "Sword_Regular_B_Rec",
	"Sword_Regular_C", "Sword_Regular_Combo", "TreeChopping", "Walk_Carry", "Yes",
	"Zombie_Idle", "Zombie_Scratch", "Zombie_Walk_Fwd",
]
## Unreal Mannequin bone names, not Mixamo's - no shared prefix to strip, so
## this is an explicit map instead. Finger chains map joint-for-joint;
## without them every clip fell back to MotusMan's curled finger rest pose.
const BONE_MAP: Dictionary = {
	&"pelvis": &"Hips",
	&"spine_01": &"Spine",
	&"spine_02": &"Spine1",
	&"spine_03": &"Spine2",
	&"neck_01": &"Neck",
	&"Head": &"Head",
	&"clavicle_r": &"RightShoulder",
	&"upperarm_r": &"RightArm",
	&"lowerarm_r": &"RightForeArm",
	&"hand_r": &"RightHand",
	&"index_01_r": &"RightHandIndex1",
	&"index_02_r": &"RightHandIndex2",
	&"index_03_r": &"RightHandIndex3",
	&"index_04_leaf_r": &"RightHandIndex4",
	&"middle_01_r": &"RightHandMiddle1",
	&"middle_02_r": &"RightHandMiddle2",
	&"middle_03_r": &"RightHandMiddle3",
	&"middle_04_leaf_r": &"RightHandMiddle4",
	&"pinky_01_r": &"RightHandPinky1",
	&"pinky_02_r": &"RightHandPinky2",
	&"pinky_03_r": &"RightHandPinky3",
	&"pinky_04_leaf_r": &"RightHandPinky4",
	&"ring_01_r": &"RightHandRing1",
	&"ring_02_r": &"RightHandRing2",
	&"ring_03_r": &"RightHandRing3",
	&"ring_04_leaf_r": &"RightHandRing4",
	&"thumb_01_r": &"RightHandThumb1",
	&"thumb_02_r": &"RightHandThumb2",
	&"thumb_03_r": &"RightHandThumb3",
	&"thumb_04_leaf_r": &"RightHandThumb4",
	&"clavicle_l": &"LeftShoulder",
	&"upperarm_l": &"LeftArm",
	&"lowerarm_l": &"LeftForeArm",
	&"hand_l": &"LeftHand",
	&"index_01_l": &"LeftHandIndex1",
	&"index_02_l": &"LeftHandIndex2",
	&"index_03_l": &"LeftHandIndex3",
	&"index_04_leaf_l": &"LeftHandIndex4",
	&"middle_01_l": &"LeftHandMiddle1",
	&"middle_02_l": &"LeftHandMiddle2",
	&"middle_03_l": &"LeftHandMiddle3",
	&"middle_04_leaf_l": &"LeftHandMiddle4",
	&"pinky_01_l": &"LeftHandPinky1",
	&"pinky_02_l": &"LeftHandPinky2",
	&"pinky_03_l": &"LeftHandPinky3",
	&"pinky_04_leaf_l": &"LeftHandPinky4",
	&"ring_01_l": &"LeftHandRing1",
	&"ring_02_l": &"LeftHandRing2",
	&"ring_03_l": &"LeftHandRing3",
	&"ring_04_leaf_l": &"LeftHandRing4",
	&"thumb_01_l": &"LeftHandThumb1",
	&"thumb_02_l": &"LeftHandThumb2",
	&"thumb_03_l": &"LeftHandThumb3",
	&"thumb_04_leaf_l": &"LeftHandThumb4",
	&"thigh_r": &"RightUpLeg",
	&"calf_r": &"RightLeg",
	&"foot_r": &"RightFoot",
	&"ball_r": &"RightToeBase",
	&"thigh_l": &"LeftUpLeg",
	&"calf_l": &"LeftLeg",
	&"foot_l": &"LeftFoot",
	&"ball_l": &"LeftToeBase",
}
## Arm bones retarget via position-based "swing" instead of the rotation
## delta every other bone uses (see _swing_retarget's doc comment) - full
## rotation transfer kept spreading the arms into a T-pose even with the
## delta computed in global space. Each entry names the child bone used to
## derive "which way is this bone currently pointing".
const SWING_BONES: Dictionary = {
	&"RightShoulder": &"RightArm",
	&"RightArm": &"RightForeArm",
	&"RightForeArm": &"RightHand",
	&"LeftShoulder": &"LeftArm",
	&"LeftArm": &"LeftForeArm",
	&"LeftForeArm": &"LeftHand",
}
## Legacy hand-mode comparison retained until the humanoid retarget work is
## manually accepted and the old delta/swing paths can be removed. The normal
## `use_humanoid_retarget` path ignores this mode and retargets hands/fingers
## through the same parent-rest conversion as the rest of the skeleton.
const HAND_BONES: PackedStringArray = ["RightHand", "LeftHand"]
enum HandRetarget {
	## Locked to relaxed_idle's wrist pose all clip long (original behavior -
	## loses aim/punch/hit direction entirely).
	FROZEN,
	## Same global rest-relative delta transfer the spine/legs use.
	DELTA_ROTATION,
	## Source hand's own LOCAL rotation applied directly under the target
	## forearm's retargeted global pose - no rest-delta math, assumes both
	## rigs' wrist axes are similarly oriented.
	LOCAL_COPY,
}
@export var hand_retarget_mode: HandRetarget = HandRetarget.DELTA_ROTATION

## Legs default to the same global rest-relative delta transfer as spine - fine for a walk
## cycle's shallow knee bend, but a deep crouch/hunch (e.g. Pistol_Aim_Down) exposes the same
## rig-axis-mismatch problem that pushed arms onto swing retargeting: a ~59 degree secondary-axis
## "twist" shows up on the knee for that clip, where a real hinge joint should show almost none -
## the leg swings out sideways instead of just bending forward. SWING reuses the exact same
## technique arms use, on the leg chain.
const LEG_SWING_MAP: Dictionary = {
	&"RightUpLeg": &"RightLeg",
	&"RightLeg": &"RightFoot",
	&"LeftUpLeg": &"LeftLeg",
	&"LeftLeg": &"LeftFoot",
}
enum LegRetarget {
	## Original behavior - full rest-relative delta, same as spine.
	DELTA_ROTATION,
	## Position-based swing, same technique/tradeoffs as arms (no twist, e.g.
	## foot-turn-out doesn't survive).
	SWING,
}
@export var leg_retarget_mode: LegRetarget = LegRetarget.DELTA_ROTATION

## Uses the same model-space local-pose conversion as Godot 4.6's
## RetargetModifier3D. The legacy swing/delta modes remain available only
## so the throwaway comparison scene can show the broken implementations
## beside this one; gameplay and normal debug previews use this path.
@export var use_humanoid_retarget := true
## Rough forward speeds (m/s) the clips were authored at, for foot matching.
const WALK_REF_SPEED := 1.6
const STRAFE_REF_SPEED := 2.05
const SPRINT_REF_SPEED := 5.8
const CROUCH_REF_SPEED := 1.7
const LOCOMOTION_BLEND_TIME := 0.18
const MOVING_LANDING_BLEND_TIME := 0.22 # (0.15: a shin turned 53 degrees in one frame, transition_snap_lab)
const JUMP_START_BLEND_TIME := 0.18 # (0.1: arms and shins turned 30-74 degrees in one frame)
const JUMP_PHASE_SPEED := 2.5
const JUMP_LAND_BLEND_TIME := 0.25
## Camera pitch/yaw in radians, pushed by the player each physics tick.
var head_pitch := 0.0
var head_yaw := 0.0
var locomotion_torso_yaw := 0.0
var stair_balance_offset := 0.0
## The "moves" library for gameplay animations and debug clip retargeting.
var _lib: AnimationLibrary
## Labs with many dummies set this while they add them: the bodies of one character share their clip library (built once).
static var share_clips := false
static var _shared_libs: Dictionary = {}
## The standing idle made of the generated one-breath clips with variation (deep breaths, head turns, sways: PlayerIdleVariation). Off by default: the game's idle is still the imported one.
var generated_idle_enabled := false:
	set(value):
		generated_idle_enabled = value
		if value:
			_setup_generated_idle()
var _idle_variation: PlayerIdleVariation
var _held_pose: Animation
var _look_pose_modifier: PlayerLookPoseModifier
var _hand_grip_modifier: PlayerHandGripModifier
var _torch_arm_modifier: PlayerTorchArmModifier
var _skeleton_visualizer: PlayerSkeletonDebugVisualizer
var _flashlight_attachment: BoneAttachment3D
var _flashlight_model: Node3D
var _equipped_attachment: BoneAttachment3D
var _held_fit_pending := false
var _equipped_model: Node3D
## Remembered so swap_character() can restore it after rebuilding the skeleton.
var _equipped_item: Item
var _airborne := false
var _preserved_ground_pose_fall := false
var _landing_time_left := 0.0
var _action_animation := &""
var _action_contact_ratio := -1.0
var _action_contact_emitted := false
## Prevents update_motion() from replacing a debug-preview clip until gameplay resumes.
## Only applies while the player stands still.
var _debug_preview_active := false
var _locomotion_active := false
var _locomotion_stop_timer := 0.0
var _last_movement_input := Vector2.ZERO
## Smoothed version of movement_input used only for animation clip selection.
## Lerps at ~8/s so rapid A-D tapping does not flicker between walk_left/walk_right.
var _anim_input_smoothed := Vector2.ZERO

## Visual character scene, instantiated in _setup_character_scene().
@export var character_scene: PackedScene = preload(
		"res://assets/models/pistol_starter/Animation/In-Place/W1_Stand_Aim_Idle_IPC.fbx")

## The instantiated character_scene root. Not @onready - it has to exist
## before skeleton/anim_player/mesh can be found as its descendants, so
## _setup_character_scene() builds all four together, explicitly, first
## thing in _ready().
var character: Node3D
var anim_player: AnimationPlayer
var skeleton: Skeleton3D
var mesh: MeshInstance3D

## Computed once in _setup_character_scene() and reused for every clip
## _retarget_clip() bakes (~15 calls during _ready() alone) - detecting the
## skeleton's bone convention and building a full humanoid_map on every
## single call would be redundant, avoidable work.
var _retarget_config: HumanoidRetargeter.BoneMapConfig

## role name (the same canonical names BONE_MAP's values and player.gd's TORSO_CLEARANCE keys
## use, e.g. "Head"/"Spine2"/"LeftShoulder") -> the *current* skeleton's own real bone name.
## Identity for MotusMan (its bones already use these names literally) but not for a prefixed
## skin like x_bot ("mixamorig_Head") - anything outside this script that looks up a bone by its
## canonical role name (player.gd's head/torso-clearance tracking) must resolve through
## resolve_bone_name() rather than assuming the plain role name is also the real bone name.
var _target_humanoid_map: Dictionary

## Tool instances can disable gameplay idle to expose the imported pose.
var autoplay_default_animation := true
var locomotion_playback_scale := 1.0 # Per-instance tool slow motion; gameplay stays 1.0.
## Signed slope under the feet in degrees (player.gd): positive going uphill, negative going downhill, 0 in the air.
var floor_slope_deg := 0.0
var ahead_slope_deg := 0.0 ## the ground just ahead, when it is one smooth ramp (Player._ahead_slope_deg)
var floor_tilt_deg := 0.0 ## the surface angle under the feet whichever way the walk goes (Player)
var _tilt_time := 0.0
var _fall_line_time := 0.0
var _strafe_tilt_time := 0.0 # builds while the floor is tilted, drains twice as fast otherwise: a frame off the floor at 3 m/s down a ramp must not drop the cap that keeps it from happening
const SLOPE_ENTER_DEG := 10.0 ## the game's own thresholds (task 095)
const SLOPE_EXIT_DEG := 7.0
const STRAFE_SLOPE_PACE := 1.0 # a sideways walk keeps this share of the forward slope walk's pace limit
const STRAFE_CAP_HOLD := 0.1 # s the floor must stay tilted before the cap (a stair tread flattens it every 0.2 s or so)
const SLOPE_SMOOTHING := 4.0
const SLOPE_FLAT_DEG := 4.0
## On a ramp the foot IK may sink the pelvis this far while walking (its default, 0.06 m, leaves the trailing foot hanging in the air), and its
## ground-height filter (made for steps and pits, it lets a foot's ground follow a drop only at 3 m/s) is off: it kept planted feet 5-15 cm up.
const SLOPE_IK_PELVIS_DROP := 0.3
const SLOPE_IK_PELVIS_RATE := 1.0 ## m/s the pelvis may move while walking a ramp (default 0.25)
## Crossfade into and out of the slope clips: they differ most from the flat walk, a quick blend pops the pose.
const SLOPE_BLEND_TIME := 0.4
const SLOPE_HOLD_TIME := 0.6
const FALL_LINE_SINK_DEG := 20.0 # a ramp walked along its fall line with the flat walk sinks the pelvis from this tilt (the 15 degree one is within the flat cap)
const SLOPE_CLIP_MAX_RATE := 0.85 ## playback rate the slope clips reach at the capped climb speed
const SLOPE_CLIP_ENTRY_RATE := 1.5 ## fastest a slope clip plays, whatever the ground speed (the slow-down on entering a ramp is not raced by the legs)
var _slope_tilted_time := 0.0
var _slope_smoothed := 0.0
var _slope_clip: StringName = &""
var _slope_recent := 0.0 ## seconds left of "a slope clip played a moment ago" (the foot IK keeps the knees forward over the top of a ramp)
const SLOPE_RECENT_TIME := 1.5
var _foot_ik: FootIKV2Modifier
var _foot_ik_pelvis_drop := 0.06 ## the foot IK's own walking pelvis drop / ground filter, restored off a slope
var _foot_ik_ground_filter := true
var _foot_ik_fade := 1.0 # 1 = the foot IK at full weight, 0 = off: it fades out when a roll starts and back in after it (a hard switch popped the legs 80 degrees on a slope)
const ROLL_IK_FADE_OUT := 0.12
const ROLL_IK_FADE_IN := 0.45
var _foot_ik_pelvis_rate := 0.25
@export_range(0.0, 1.0, 0.05) var stair_cadence_match := 0.5 # stairs: 1 = clips step alike, 0 = old
## Instantiates character_scene and finds its Skeleton3D/AnimationPlayer/mesh generically - mesh
## is "the first MeshInstance3D found", matching MotusMan's own single-mesh shape today.
func _setup_character_scene() -> void:
	# a character built in code (the editor's saved human, HumanAvatar, task 106) instead of a scene file
	_character_is_avatar = _avatar != null
	character = _avatar if _avatar != null else character_scene.instantiate() as Node3D
	_avatar = null
	character.name = &"Character"
	add_child(character)
	skeleton = character.find_child("Skeleton3D", true, false) as Skeleton3D
	anim_player = character.find_child("AnimationPlayer", true, false) as AnimationPlayer
	if anim_player == null:
		anim_player = AnimationPlayer.new()
		anim_player.name = &"AnimationPlayer"
		character.add_child(anim_player)
	# "Skeleton3D:bone" tracks resolve via root_node; Blender's Armature wrapper nests it deeper.
	anim_player.root_node = anim_player.get_path_to(skeleton.get_parent())
	var meshes := character.find_children("*", "MeshInstance3D", true, false)
	mesh = meshes[0] as MeshInstance3D if not meshes.is_empty() else null
	_target_humanoid_map = _detect_target_humanoid_map(skeleton, "" if _character_is_avatar else character_scene.resource_path)
	_retarget_config = HumanoidRetargeter.build_bone_map_config(BONE_MAP, _target_humanoid_map)

## The saved human's shirt and trousers hang and swing on the GPU cloth solver (about 1 ms a frame each); off: they follow the skeleton like skin.
@export var simulate_avatar_cloth := true
## A prebuilt character node to adopt in the next _setup_character_scene() (HumanAvatar.build); consumed there.
var _avatar: Node3D = null
## True while the character is a built one (no catalog entry: no stored cosmetics, no catalog humanoid map).
var _character_is_avatar := false

func _ready() -> void:
	_apply_stored_profile_character()
	_setup_character_scene()
	_build_character_visuals()
	call_deferred(&"_cloth_pose_taps_last")

## The cloth solvers of the saved human read the skeleton's final pose through a tap that has to be the LAST modifier (after the foot IK and the others added above).
func _cloth_pose_taps_last() -> void:
	if character == null or not character.has_meta(&"human_cloth_solvers"):
		return
	for solver: Variant in character.get_meta(&"human_cloth_solvers"):
		var tap: SkeletonModifier3D = (solver as GPUClothSolver).get_pose_tap() if is_instance_valid(solver) else null
		if tap != null:
			tap.call(&"move_last")

## Spawns as the Creator's chosen catalog character (ui/character_creator.gd via PlayerProfile).
func _apply_stored_profile_character() -> void:
	if OS.get_environment("PLAYER_STOCK_CHARACTER") != "":
		return   # (the checks' own character: the results must not depend on the character the user saved on this machine)
	if PlayerProfile.human_character != "":
		# the character saved by the parametric human editor (task 106)
		_avatar = HumanAvatar.build_saved(PlayerProfile.human_character, "user://characters", simulate_avatar_cloth, true)   # (the hair grows on a worker thread: the scene opens in about a second and a half, the hair follows)
		if _avatar != null:
			return
		push_warning("PlayerBody: the saved character '%s' could not be loaded; the default character instead" % PlayerProfile.human_character)
	if not PlayerProfile.has_profile:
		return
	var model_path: String = _stored_profile_info().get("model_path", "")
	var scene: Variant = load(model_path) if not model_path.is_empty() else null
	if scene is PackedScene:
		character_scene = scene

func _stored_profile_info() -> Dictionary:
	return CharacterCatalog.list_all().get(PlayerProfile.character_kind, {})

var _cosmetic_attachments: Dictionary = {}

## Applies the Creator's cosmetic choices if character_scene matches the stored kind_id.
func _apply_stored_profile_cosmetics() -> void:
	if _character_is_avatar:
		return
	var info := _stored_profile_info()
	if String(info.get("model_path", "")) != character_scene.resource_path:
		return
	PlayerBodyCosmetics.apply_skin_tone(
			character, PlayerProfile.character_kind, PlayerProfile.skin_tone)
	PlayerBodyCosmetics.apply_eye_color(
			character, PlayerProfile.character_kind, PlayerProfile.eye_color_id)
	_cosmetic_attachments = PlayerBodyCosmetics.apply_head_attachments(
			skeleton, resolve_bone_name(&"Head"), PlayerProfile.character_kind,
			PlayerProfile.hairstyle_id, PlayerProfile.facial_hair_id, PlayerProfile.eyebrows_id,
			PlayerProfile.hair_color_id, _cosmetic_attachments)

## Rebuilds everything _ready() built around the skeleton - material, the look/hand-grip/
## foot-IK/balance modifiers, the held flashlight attachment, and the full retargeted "moves"
## library - all of which reference the specific Skeleton3D/AnimationPlayer
## _setup_character_scene() just found and can't outlive it. Shared by _ready() and
## swap_character() (a later runtime re-skin) so there is exactly one place this happens.
func _build_character_visuals() -> void:
	# Lets the debug menu's animation preview keep looping while the pause
	# menu has the rest of the game (including this node's own parent,
	# Player, which is PAUSABLE by design) frozen.
	anim_player.process_mode = Node.PROCESS_MODE_ALWAYS
	anim_player.callback_mode_process = AnimationMixer.ANIMATION_CALLBACK_MODE_PROCESS_PHYSICS
	_apply_skin_texture_fallback()
	_look_pose_modifier = PlayerLookPoseModifier.new()
	_look_pose_modifier.name = &"LookPoseModifier"
	_look_pose_modifier.player_body = self
	skeleton.add_child(_look_pose_modifier)
	skeleton.set_modifier_callback_mode_process(Skeleton3D.MODIFIER_CALLBACK_MODE_PROCESS_PHYSICS)
	_foot_ik = FOOT_IK_V2_INSTALL.install(self, skeleton) # the foot IK: last, so it corrects the pose every other modifier made
	_foot_ik_pelvis_drop = _foot_ik.moving_pelvis_drop
	_foot_ik_ground_filter = _foot_ik.ground_filter
	_foot_ik_pelvis_rate = _foot_ik.moving_pelvis_rate
	_foot_ik.foot_lock = true # a resting foot stays planted while the body turns, and steps once the twist is too far (it slid with the body before)
	_setup_held_flashlight()

	# The clips of a character are the same for every body of it: a lab that builds many dummies (`share_clips`) builds them once and shares the library (read only).
	var lib: AnimationLibrary = null
	var lib_key := ""
	if share_clips:
		lib_key = "%s|%s|%s" % [PlayerProfile.human_character, skeleton.get_bone_count(), skeleton.get_bone_global_rest(skeleton.get_bone_count() / 2)]
		lib = _shared_libs.get(lib_key) as AnimationLibrary
	var fresh := lib == null
	if fresh:
		lib = AnimationLibrary.new()
		for key: StringName in CLIPS:
			var clip_root: Node = (load(CLIP_DIR + CLIPS[key] + ".fbx") as PackedScene).instantiate()
			var clip_ap := clip_root.find_child("AnimationPlayer", true, false) as AnimationPlayer
			var anim := clip_ap.get_animation(CLIPS[key]).duplicate() as Animation
			anim.loop_mode = Animation.LOOP_LINEAR
			lib.add_animation(key, anim)
			clip_root.free()
		_held_pose = lib.get_animation(&"relaxed_idle")
		for gameplay_name: StringName in UAL_GAMEPLAY_CLIPS:
			var source_name: StringName = UAL_GAMEPLAY_CLIPS[gameplay_name]
			var clip_path := UAL_PATH
			if USE_UNREAL_CLIPS and UNREAL_GAMEPLAY_CLIPS.has(gameplay_name):
				clip_path = UNREAL_CLIP_DIR + String(UNREAL_GAMEPLAY_CLIPS[gameplay_name]) + ".scn"
				source_name = UNREAL_GAMEPLAY_CLIPS[gameplay_name]
			var retargeted := _retarget_clip(clip_path, source_name, _held_pose,
					String(gameplay_name) in UAL_LOOPING_GAMEPLAY_CLIPS)
			if gameplay_name == &"unarmed_idle":
				HumanoidRetargeter.smooth_idle_leg_loop(retargeted, _target_humanoid_map)
			lib.add_animation(gameplay_name, retargeted)
		for gameplay_name: StringName in UAL2_GAMEPLAY_CLIPS:
			var source_name: StringName = UAL2_GAMEPLAY_CLIPS[gameplay_name]
			lib.add_animation(gameplay_name,
					_retarget_clip(UAL2_PATH, source_name, _held_pose,
							String(gameplay_name) in UAL_LOOPING_GAMEPLAY_CLIPS))
	else:
		_held_pose = lib.get_animation(&"relaxed_idle")
	if fresh and USE_UNREAL_CLIPS and UNREAL_GAMEPLAY_CLIPS.has(&"unarmed_idle") and lib.has_animation(&"unarmed_torch_idle"):
		# the torch pose is the arms of the lantern idle on the legs and body of the idle that plays without it (a whole lantern idle of another library moved the legs)
		var torch_idle := _arms_over(lib.get_animation(&"unarmed_idle"), lib.get_animation(&"unarmed_torch_idle"))
		lib.remove_animation(&"unarmed_torch_idle")
		lib.add_animation(&"unarmed_torch_idle", torch_idle)
	if lib.has_animation(&"unarmed_torch_idle"):
		# while the body plays another clip (walking, running, crouching, falling) the torch arm is held in the torch idle's pose
		_torch_arm_modifier = PlayerTorchArmModifier.from_clips(skeleton, lib.get_animation(&"unarmed_idle"), lib.get_animation(&"unarmed_torch_idle"), _is_arm_track)
		skeleton.add_child(_torch_arm_modifier)
		skeleton.move_child(_torch_arm_modifier, 0)   # (first: right after the animation, before the look and the foot IK)
	if fresh:
		PlayerStairClips.add_to(lib, self)
		if OS.has_environment("PLAYER_GVHMR_PACK"): # (off by default) the clips made from generated video, as "gvhmr_<Name>"
			GvhmrPack.add_to(lib, skeleton, _target_humanoid_map)
		PlayerDirectionalLocomotionLibrary.add_directional_crouch_clips(
				lib, skeleton, _target_humanoid_map)
		PlayerTempWalk.apply_side(lib, self) # after the strafe clips, which would overwrite it
		PlayerSlopeClips.add_to(lib, self)
	if share_clips and fresh:
		_shared_libs[lib_key] = lib
	_lib = lib
	anim_player.add_animation_library(&"moves", lib)
	if generated_idle_enabled:
		_setup_generated_idle()
	anim_player.animation_finished.connect(_on_animation_finished)
	if autoplay_default_animation:
		anim_player.play("moves/unarmed_idle")
		# Publish idle before a zero-delta refresh can cache the imported pose as IK history (025).
		anim_player.advance(0.0)
	_apply_stored_profile_cosmetics()
## `base` with the arm tracks (shoulders, arms, forearms, hands and fingers) of `arms` in place of its own.
static func _arms_over(base: Animation, arms: Animation) -> Animation:
	var result := base.duplicate() as Animation
	for track in range(result.get_track_count() - 1, -1, -1):
		if _is_arm_track(result.track_get_path(track)):
			result.remove_track(track)
	for track in arms.get_track_count():
		if _is_arm_track(arms.track_get_path(track)):
			arms.copy_track(track, result)
	return result


static func _is_arm_track(path: NodePath) -> bool:
	var bone := String(path.get_subname(0))
	return bone.contains("Shoulder") or bone.contains("Arm") or bone.contains("Hand")


## Swaps the live player's visible skin at runtime. Rebuilds the character
## subtree, restores equipped/held attachments, and updates modifiers.
func swap_character(new_character_scene: PackedScene, new_avatar: Node3D = null) -> void:
	var previous_torch_visible := is_instance_valid(_flashlight_model) and _flashlight_model.visible
	var previous_item := _equipped_item
	if character != null:
		character.free()
	# character.free() already destroyed all of these (they're children of
	# the old skeleton, which was itself a child of character) - null them
	# out rather than leave stale references to freed instances. Without
	# this, set_equipped_item()/_setup_held_flashlight() below would call
	# .free() a second time on an already-freed object.
	_look_pose_modifier = null
	_hand_grip_modifier = null
	_torch_arm_modifier = null
	_skeleton_visualizer = null
	_flashlight_attachment = null
	_flashlight_model = null
	_equipped_attachment = null
	_equipped_model = null
	_cosmetic_attachments = {}
	character_scene = new_character_scene
	_avatar = new_avatar
	_setup_character_scene()
	_build_character_visuals()
	set_equipped_item(previous_item)
	set_held_flashlight_visible(previous_torch_visible)
	character_changed.emit()

## Resolves a canonical role name (BONE_MAP's values, and the same names
## player.gd's TORSO_CLEARANCE keys use - "Head", "Spine2", "LeftShoulder",
## etc.) to the *current* skeleton's own real bone name. Identity for
## MotusMan (its bones already use these names literally); not for a
## prefixed skin ("Head" -> "mixamorig_Head" on x_bot). Falls back to the
## role name itself if unmapped, matching the old hardcoded-name behavior
## for any role a target skeleton's humanoid_map doesn't cover.
func resolve_bone_name(role: StringName) -> StringName:
	return StringName(_target_humanoid_map.get(role, role))


## Debug menu "Show Skeleton" toggle - lazily builds the visualizer on
## first use so a player who never opens the debug menu never pays for it.
func set_skeleton_visible(enabled: bool) -> void:
	if _skeleton_visualizer == null:
		if not enabled:
			return
		_skeleton_visualizer = SKELETON_VISUALIZER.new() as PlayerSkeletonDebugVisualizer
		skeleton.add_child(_skeleton_visualizer)
	_skeleton_visualizer.mesh_instance.visible = enabled


## Copies a differently-rigged clip's tracks onto MotusMan's skeleton via BONE_MAP. Deltas are
## computed and reapplied in GLOBAL (skeleton-root) space, not each bone's parent-relative local
## space - see BONE_MAP's doc comment for why: a naive local-space "delta from own rest,
## reapplied to target's own rest" compounds the two rigs' differing bone-forward-axis
## conventions at every parent hop, and arms sit 6-7 hops deep (through the whole spine) versus
## 3-4 for legs, which is exactly why legs retargeted fine before while arms spread into a T-pose
## every time. Working in global space means each bone's delta is only ever relative to its OWN
## rest, with no compounding, regardless of chain depth.
##
## This requires resampling the source clip at fixed intervals (its own keyframe times aren't
## used directly) because a bone's global pose depends on its whole ANIMATED ancestor chain, not
## just its own track.
const RETARGET_SAMPLE_HZ := 30.0

func _retarget_clip(fbx_path: String, anim_name: StringName, held_pose: Animation,
		force_loop: bool = false) -> Animation:
	var clip_root: Node = (load(fbx_path) as PackedScene).instantiate()
	var clip_ap := clip_root.find_child("AnimationPlayer", true, false) as AnimationPlayer
	var src_skeleton := clip_root.find_child("Skeleton3D", true, false) as Skeleton3D
	var src: Animation = null
	for lib_name in clip_ap.get_animation_library_list():
		var candidate_lib := clip_ap.get_animation_library(lib_name)
		if candidate_lib.has_animation(anim_name):
			src = candidate_lib.get_animation(anim_name)
			break

	# The real gameplay path (use_humanoid_retarget defaults true) delegates entirely to
	# HumanoidRetargeter - proven bit-for-bit equivalent to this function's own former inline
	# copy of the same algorithm. Everything below this early return is debug-only scaffolding
	# for the throwaway hand/leg retarget-mode comparison scene, never reached in real gameplay.
	if use_humanoid_retarget:
		var anim := HumanoidRetargeter.retarget_clip(
				src_skeleton, src, skeleton, _retarget_config, force_loop)
		clip_root.free()
		return anim

	# Which source track (if any) drives each source bone's rotation/position.
	var bone_tracks: Dictionary = {}
	for t in src.get_track_count():
		var path := src.track_get_path(t)
		if path.get_subname_count() == 0:
			continue
		var bone_name := StringName(path.get_subname(0))
		if not bone_tracks.has(bone_name):
			bone_tracks[bone_name] = {}
		var track_type := src.track_get_type(t)
		if track_type == Animation.TYPE_ROTATION_3D:
			bone_tracks[bone_name]["rot"] = t
		elif track_type == Animation.TYPE_POSITION_3D:
			bone_tracks[bone_name]["pos"] = t

	var anim := Animation.new()
	anim.length = src.length
	anim.loop_mode = Animation.LOOP_LINEAR if force_loop else src.loop_mode

	var out_rot_track: Dictionary = {}
	for src_name in BONE_MAP:
		var target_name: StringName = BONE_MAP[src_name]
		if ((target_name in HAND_BONES and hand_retarget_mode == HandRetarget.FROZEN)
				or not bone_tracks.has(src_name)
				or skeleton.find_bone(target_name) < 0 or src_skeleton.find_bone(src_name) < 0):
			continue
		var track := anim.add_track(Animation.TYPE_ROTATION_3D)
		anim.track_set_path(track, NodePath("Skeleton3D:" + String(target_name)))
		out_rot_track[target_name] = track
	var out_pos_track := -1
	if bone_tracks.has(&"pelvis"):
		out_pos_track = anim.add_track(Animation.TYPE_POSITION_3D)
		anim.track_set_path(out_pos_track, NodePath("Skeleton3D:Hips"))

	var reverse_map: Dictionary = {}
	for src_name in BONE_MAP:
		reverse_map[BONE_MAP[src_name]] = src_name
	var sample_count := int(ceil(src.length * RETARGET_SAMPLE_HZ)) + 1
	for i in sample_count:
		var time: float = minf(i / RETARGET_SAMPLE_HZ, src.length)

		# Pass 1: fully pose the SOURCE skeleton for this sample first, every
		# mapped bone at once - SWING_BONES needs to look ahead at its own
		# child's animated position, which only exists once the whole source
		# pose for this instant has actually been applied.
		for src_name in BONE_MAP:
			var src_idx := src_skeleton.find_bone(src_name)
			if src_idx < 0 or not bone_tracks.has(src_name):
				continue
			var tracks: Dictionary = bone_tracks[src_name]
			var local_rot := src_skeleton.get_bone_rest(src_idx).basis.get_rotation_quaternion()
			if tracks.has("rot"):
				local_rot = src.rotation_track_interpolate(tracks["rot"], time)
			src_skeleton.set_bone_pose_rotation(src_idx, local_rot)
			if tracks.has("pos"):
				src_skeleton.set_bone_pose_position(
						src_idx, src.position_track_interpolate(tracks["pos"], time))

		# Pass 2: compute each target bone's retargeted GLOBAL pose, parent
		# first (BONE_MAP lists each chain root-to-leaf), then convert down to target-local for storage.
		var target_global: Dictionary = {}
		for src_name in BONE_MAP:
			var target_name: StringName = BONE_MAP[src_name]
			var target_idx := skeleton.find_bone(target_name)
			var src_idx := src_skeleton.find_bone(src_name)
			if target_idx < 0 or src_idx < 0 or not bone_tracks.has(src_name):
				continue
			var is_hand := target_name in HAND_BONES
			if is_hand and hand_retarget_mode == HandRetarget.FROZEN:
				continue
			var target_rest := skeleton.get_bone_global_rest(target_idx)
			var target_basis: Basis
			var target_origin: Vector3 = target_rest.origin
			if is_hand and hand_retarget_mode == HandRetarget.LOCAL_COPY:
				var parent_idx := skeleton.get_bone_parent(target_idx)
				var target_parent_global: Transform3D = target_global.get(
						parent_idx, skeleton.get_bone_global_rest(parent_idx)) if parent_idx >= 0 else Transform3D()
				target_basis = target_parent_global.basis * src_skeleton.get_bone_pose(src_idx).basis
			elif SWING_BONES.has(target_name) and reverse_map.has(SWING_BONES[target_name]):
				target_basis = _swing_retarget(src_skeleton, src_idx, skeleton, target_idx,
						src_skeleton.find_bone(reverse_map[SWING_BONES[target_name]]),
						skeleton.find_bone(SWING_BONES[target_name]))
			elif (leg_retarget_mode == LegRetarget.SWING and LEG_SWING_MAP.has(target_name)
					and reverse_map.has(LEG_SWING_MAP[target_name])):
				target_basis = _swing_retarget(src_skeleton, src_idx, skeleton, target_idx,
						src_skeleton.find_bone(reverse_map[LEG_SWING_MAP[target_name]]),
						skeleton.find_bone(LEG_SWING_MAP[target_name]))
			else:
				var src_rest := src_skeleton.get_bone_global_rest(src_idx)
				var src_pose_global := PlayerBodyPoseMathNative.manual_global_pose(src_skeleton, src_idx)
				var delta := src_rest.basis.inverse() * src_pose_global.basis
				target_basis = target_rest.basis * delta
				if target_name == &"Hips":
					var offset: Vector3 = src_pose_global.origin - src_rest.origin
					offset.x = 0.0
					offset.z = 0.0
					target_origin = target_rest.origin + offset
			var pose_global := Transform3D(target_basis, target_origin)
			target_global[target_idx] = pose_global
			var parent_idx := skeleton.get_bone_parent(target_idx)
			var parent_global: Transform3D = target_global.get(
					parent_idx, skeleton.get_bone_global_rest(parent_idx)) if parent_idx >= 0 else Transform3D()
			var local := parent_global.affine_inverse() * pose_global
			if out_rot_track.has(target_name):
				anim.track_insert_key(out_rot_track[target_name], time, local.basis.get_rotation_quaternion())
			if target_name == &"Hips" and out_pos_track >= 0:
				anim.track_insert_key(out_pos_track, time, local.origin)
	clip_root.free()
	if hand_retarget_mode == HandRetarget.FROZEN:
		for hand_bone in HAND_BONES:
			PlayerBodyPoseMathNative.bake_held_track(anim, hand_bone, held_pose, src.length)
	return anim


## Detects target_skeleton's own bone-naming convention (MotusMan by default, but not assumed)
## and returns its role-name -> real-bone-name table (role names being BONE_MAP's target-side
## convention, e.g. "Hips"/"Head"/"LeftShoulder"). Used both to build this skeleton's
## BoneMapConfig and, via resolve_bone_name(), by anything outside the retargeter that needs one
## specific bone by its canonical role. Prefers a catalog manifest's own curated humanoid_map
## over re-detecting one from the skeleton - detect_bone_prefix() only recognizes
## "<prefix>Hips"/"B-hips" conventions, not every bone naming a catalog character might use.
## Falls back to the original re-detection for anything not in the catalog.
static func _detect_target_humanoid_map(
		target_skeleton: Skeleton3D, model_path: String) -> Dictionary:
	for info: Dictionary in CharacterCatalog.list_all().values():
		if String(info.get("model_path", "")) == model_path:
			var humanoid_map: Dictionary = info.get("humanoid_map", {})
			if not humanoid_map.is_empty():
				return humanoid_map
	var prefix = HumanoidRetargeter.detect_bone_prefix(target_skeleton)
	return (
			CharacterEditorRigHandler.auto_map(target_skeleton)
			if prefix == null or prefix == "B-"
			else CharacterEditorRigHandler.full_map_from_prefix(target_skeleton, prefix))


## Retargets a bone by matching WHERE IT POINTS (its own to its child's global position, i.e.
## the direction of the bone itself in world space) rather than transferring its full rotation.
## Positions carry no "which local axis means forward" ambiguity at all, so this sidesteps the
## exact question full rotation transfer needs to get right - and gets wrong for the arms
## specifically, every attempt so far (spread into a T-pose). Trade-off: no roll/twist (e.g.
## forearm pronation) survives, only the swing - not very visible on this rig at typical camera
## distance for a walk cycle.
##
## This world-space version is known to overcorrect a bone low in a heavily-pre-rotated chain
## (e.g. a knee under a hip that's bent forward a lot - see
## docs/task_history/ual_animation_retargeting.md "Bug 3 update 3"). A parent-relative rework was
## attempted twice and made things worse (see "Bug 3 update 4" in that history) - re-expressing
## the swing in the parent's own local axis convention reintroduces exactly the axis-mismatch
## problem this world-space approach was built to avoid in the first place. Reverted to this
## version deliberately; do not re-attempt the same parent-relative approach without a
## fundamentally different idea for avoiding that.
func _swing_retarget(src_skel: Skeleton3D, src_idx: int, target_skel: Skeleton3D, target_idx: int,
		src_child_idx: int, target_child_idx: int) -> Basis:
	var target_rest := target_skel.get_bone_global_rest(target_idx)
	if src_child_idx < 0 or target_child_idx < 0:
		return target_rest.basis
	var src_rest_dir := (src_skel.get_bone_global_rest(src_child_idx).origin
			- src_skel.get_bone_global_rest(src_idx).origin).normalized()
	var src_pose_dir := (PlayerBodyPoseMathNative.manual_global_pose(src_skel, src_child_idx).origin
			- PlayerBodyPoseMathNative.manual_global_pose(src_skel, src_idx).origin).normalized()
	var swing := PlayerBodyPoseMathNative.swing_between(src_rest_dir, src_pose_dir)
	return swing * target_rest.basis


func _process(_delta: float) -> void:
	_update_action_contact()


func _update_action_contact() -> void:
	if (_action_animation == &"" or _action_contact_emitted
			or _action_contact_ratio < 0.0
			or anim_player.current_animation != _action_animation):
		return
	var animation := anim_player.get_animation(_action_animation)
	if animation == null or animation.length <= 0.0:
		return
	if anim_player.current_animation_position >= animation.length * _action_contact_ratio:
		_action_contact_emitted = true
		action_contact.emit(_action_animation)


## Looking straight down would bend the neck/head further than a real neck
## can, folding the chin/hood into the chest - clamp well short of the
## camera's own pitch_limit_deg so the mesh stops before it clips.
##
## The up limit is lower than you'd expect from anatomy alone: past ~72-75
## the linear-blend skin between Neck and Head stretches visibly (the
## classic "candy wrapper" artifact large joint rotations cause on this kind
## of rig) - 60 leaves real margin below where that starts.
const MAX_BEND_DOWN_DEG := 40.0
const MAX_BEND_UP_DEG := 60.0

## Same clamp the mesh bend uses. The player reads this to keep the eye
## position locked to the actual bone pose - if the neck stops bending, the
## eye must stop moving with it instead of sliding on past the frozen mesh.
func clamp_head_pitch(p: float) -> float:
	return clampf(p, -deg_to_rad(MAX_BEND_DOWN_DEG), deg_to_rad(MAX_BEND_UP_DEG))


## The modifier's cached pose is the one rendered this frame - Skeleton3D restores the base
## animation pose after modifiers finish, so camera/clearance/trace consumers use this instead.
## Foot IK runs after the look modifier and can move bones the look cache already captured (the
## pelvis) - prefer Foot IK's final all-bone snapshot when fresh (018 finding E); the look
## modifier's own cache is the fallback for when Foot IK is inactive/suppressed/airborne.
func get_visual_bone_global_pose(bone_idx: int) -> Transform3D:
	if _look_pose_modifier != null:
		return _look_pose_modifier.get_adjusted_global_pose(bone_idx)
	return skeleton.get_bone_global_pose(bone_idx)
## Called by the player every physics tick (calls down, signals up).
func update_motion(crouched: bool, armed: bool, ground_speed: float,
		sprinting: bool, on_floor: bool, vertical_velocity: float, delta: float,
		torch_enabled: bool, movement_input: Vector2 = Vector2.ZERO,
		preserve_ground_pose_in_fall: bool = false) -> void:
	_foot_ik_follow_roll(delta)
	if _held_fit_pending and ground_speed < 0.1 and on_floor and not crouched and _equipped_model != null and _equipped_item != null: # (the fit reads the arm as it hangs when the character stands: refit once then)
		_held_fit_pending = false
		_fit_held_model(_equipped_item)
	set_held_flashlight_visible(torch_enabled)
	if _hand_grip_modifier != null:
		_hand_grip_modifier.active = false
	if _debug_preview_active:
		if ground_speed <= 0.6 and not crouched and not armed and on_floor:
			return
		_debug_preview_active = false
	if not on_floor:
		_action_animation = &""
		_action_contact_ratio = -1.0
		_action_contact_emitted = false
		_landing_time_left = 0.0
		if preserve_ground_pose_in_fall:
			_airborne = true
			_preserved_ground_pose_fall = true
			return
		_preserved_ground_pose_fall = false
		if not _airborne:
			_airborne = true
			if vertical_velocity > 0.0:
				_play_motion(&"unarmed_jump_start", JUMP_START_BLEND_TIME, JUMP_PHASE_SPEED)
			else:
				_play_motion(&"unarmed_jump", 0.1)
		elif vertical_velocity <= 0.0:
			_play_motion(&"unarmed_jump", 0.2)
		return
	var preserved_descent_landing := _airborne and _preserved_ground_pose_fall
	var moving_landing := _airborne and not preserved_descent_landing and ground_speed > 0.6
	if _airborne:
		_airborne = false
		_preserved_ground_pose_fall = false
		if not preserved_descent_landing and ground_speed <= 0.6:
			_landing_time_left = _lib.get_animation(&"unarmed_jump_land").length / JUMP_PHASE_SPEED
			_play_motion(&"unarmed_jump_land", JUMP_LAND_BLEND_TIME, JUMP_PHASE_SPEED)
			return
	if _landing_time_left > 0.0:
		_landing_time_left = maxf(_landing_time_left - delta, 0.0)
		if _landing_time_left > 0.0:
			return
	if _action_animation != &"":
		return
	var target: StringName
	var rate := 1.0
	# the slope clips walk below the usual 0.6 m/s (they run at 0.4x), which must not read as standing still
	var moving_input := (ground_speed > (0.2 if _slope_clip != &"" else 0.6)
			or (crouched and movement_input.length() > 0.1))
	if moving_input:
		_locomotion_active = true
		_locomotion_stop_timer = 0.08 # ~80ms debounce
		if movement_input.length_squared() > 0.01:
			_last_movement_input = movement_input
	elif _locomotion_stop_timer > 0.0:
		_locomotion_stop_timer = maxf(_locomotion_stop_timer - delta, 0.0)
		if _locomotion_stop_timer <= 0.0 and ground_speed <= 0.25:
			_locomotion_active = false
	else:
		_locomotion_active = false
	locomotion_torso_yaw = 0.0
	if _locomotion_active:
		var dir_input := (movement_input
				if movement_input.length_squared() > 0.01
				else _last_movement_input)
		# flicker when A and D are tapped rapidly (which shows up as shaking).
		_anim_input_smoothed = _anim_input_smoothed.lerp(dir_input, minf(delta * 8.0, 1.0))
		if crouched:
			target = PlayerDirectionalLocomotionLibrary.crouch_animation(dir_input)
			rate = minf(ground_speed / CROUCH_REF_SPEED, 1.0)
		elif sprinting:
			target = &"unarmed_sprint"
			rate = ground_speed / PlayerTempWalkNative.sprint_ref(SPRINT_REF_SPEED)
		else:
			target = PlayerDirectionalLocomotionLibrary.walk_animation(_anim_input_smoothed)
			target = PlayerStairClips.select_walk(self, target,
					false)
			target = _slope_walk(target, delta)
			rate = PlayerStairClips.walk_rate(target, ground_speed, rate)
			var is_strafe: bool = (target != &"unarmed_walk")
			var ref: float = PlayerTempWalkNative.ref_speed(target, STRAFE_REF_SPEED if is_strafe else WALK_REF_SPEED)
			if PlayerStairClips.is_stair_target(target):
				ref = PlayerStairClips.ref_speed(target)
			elif PlayerSlopeClips.is_slope_clip(target):
				ref = PlayerSlopeClips.ref_speed(target)
			rate = ground_speed / ref
			# Backward movement: play the forward walk in reverse so feet step
			# backward naturally without needing a separate authored clip.
			var smooth_norm := _anim_input_smoothed.normalized()
			if not is_strafe and smooth_norm.y > 0.2:
				rate = -rate
	elif crouched:
		target = &"unarmed_crouch_idle"
	else:
		target = &"unarmed_torch_idle" if torch_enabled else &"unarmed_idle"
		if target == &"unarmed_idle" and _idle_variation != null and _idle_variation.ready:
			var breath: Dictionary = _idle_variation.step(StringName(String(anim_player.current_animation).trim_prefix("moves/")), anim_player.current_animation_position)
			target = breath["clip"]
			rate = breath["rate"]
	if _hand_grip_modifier != null:
		_hand_grip_modifier.active = torch_enabled
	if _torch_arm_modifier != null:
		_torch_arm_modifier.update(torch_enabled and target != &"unarmed_torch_idle", delta)   # (the torch idle's own clip has the arm)
	# slope clips follow the ground speed exactly (the clamp's 0.8x floor would keep a slow walk's feet racing)
	var on_slope := _slope_clip != &"" and target == _slope_clip
	# a ramp crossed sideways plays the flat walk, but its low foot still stands 0.2 m below the high one: the pelvis has to sink as on a climb
	var on_tilt := floor_tilt_deg >= SLOPE_ENTER_DEG and not PlayerStairClips.on_staircase(self)
	_tilt_time = _tilt_time + delta if on_tilt and absf(floor_slope_deg) < SLOPE_ENTER_DEG else 0.0
	_fall_line_time = _fall_line_time + delta if on_tilt else 0.0
	_strafe_tilt_time = _strafe_tilt_time + delta if on_tilt else maxf(_strafe_tilt_time - 2.0 * delta, 0.0)
	var tilted := on_slope or _tilt_time >= SLOPE_HOLD_TIME
	var along_fall := _fall_line_time >= SLOPE_HOLD_TIME # (walking along the fall line with the flat walk: its ground drops as fast as the body, and the ground filter would hold the foot above it)
	var sinks := tilted or (along_fall and floor_tilt_deg >= FALL_LINE_SINK_DEG) # (the pelvis sinks too, the held feet stay as on the flat)
	if _foot_ik != null:
		_foot_ik.input_held = movement_input.length_squared() > 0.01 # (a held key starts the walk before the speed does: no resting foot)

		_foot_ik.turning = _action_animation == &"moves/unarmed_turn_left" or _action_animation == &"moves/unarmed_turn_right"
		_foot_ik.moving_pelvis_drop = maxf(_foot_ik_pelvis_drop, SLOPE_IK_PELVIS_DROP) if sinks else _foot_ik_pelvis_drop
		_foot_ik.ground_filter = _foot_ik_ground_filter and not on_slope and not along_fall
		_foot_ik.moving_pelvis_rate = maxf(_foot_ik_pelvis_rate, SLOPE_IK_PELVIS_RATE) if sinks else _foot_ik_pelvis_rate
		_foot_ik.stretch_when_moving = on_slope # (not `tilted`: a sideways walk on a ramp keeps its swing foot's lift, the ground-height ankle target flattened it)
		_foot_ik.sink_on_stretch = sinks
		_slope_recent = SLOPE_RECENT_TIME if on_slope else maxf(_slope_recent - delta, 0.0)
		_foot_ik.ramp_recent = _slope_recent > 0.0
	# (on a slope the rate is capped too: walking onto a ramp at 3.2 m/s, the ground speed takes ~0.2 s to fall to the climb pace, and ground_speed / ref
	# raced the legs at 1.7x on 15 deg, 2.4x on 30 and 2.9x on 45 (the slope clips' ref speed falls with the grade) for that time)
	var play_rate := minf(rate, SLOPE_CLIP_ENTRY_RATE) if on_slope else PlayerStairClips.clamp_rate(self, target, rate)
	_play_motion(target,
			MOVING_LANDING_BLEND_TIME if moving_landing else LOCOMOTION_BLEND_TIME,
			play_rate)


var _sprint_slope := false


## A sprint ends on a slope (uphill or downhill, seen ahead or underfoot): the sprint clip has no slope version and ran at full speed, so it is walked there,
## with the slope pace cap and the slope clips. Latched with the clips' enter / exit grades; stairs keep their own handling.
func slope_ends_sprint() -> bool:
	if PlayerStairClips.on_staircase(self):
		_sprint_slope = false
		return false
	var grade := maxf(absf(floor_slope_deg), absf(ahead_slope_deg))
	_sprint_slope = grade >= (SLOPE_EXIT_DEG if _sprint_slope else SLOPE_ENTER_DEG)
	return _sprint_slope


## The pace a sideways / backward walk along a steep slope may keep (the flat strafe clips have no slope version, so nothing capped them: they ran at 2.7-3 m/s and the trailing foot hung 0.3-0.45 m).
## The grade along the walk picks the slope clip whose pace limit is used; INF off a slope or when a slope clip already plays (slope_pace_cap).
func slope_strafe_cap() -> float:
	if _slope_clip != &"" or _anim_input_smoothed.y < -0.5 or absf(floor_slope_deg) < SLOPE_ENTER_DEG or _strafe_tilt_time < STRAFE_CAP_HOLD or PlayerStairClips.on_staircase(self): # (a forward walk has its slope clips)
		return INF
	var clip := PlayerSlopeClips.clip_for(floor_slope_deg, &"")
	return STRAFE_SLOPE_PACE * PlayerSlopeClips.ref_speed(clip) * PlayerSlopeClips.max_rate(clip) if clip != &"" else INF


## Fastest ground speed the active slope clip may be walked at (INF when none plays).
func slope_pace_cap() -> float:
	return PlayerSlopeClips.ref_speed(_slope_clip) * PlayerSlopeClips.max_rate(_slope_clip) if _slope_clip != &"" else INF


## The uphill / downhill cycle on a slope steeper than SLOPE_ENTER_DEG (until it flattens below SLOPE_EXIT_DEG); the flat walk otherwise.
func _slope_walk(target: StringName, delta: float) -> StringName:
	# smoothed: a stair's rounded edges report a tilted floor for a frame or two, a ramp holds its angle
	_slope_smoothed = lerpf(_slope_smoothed, floor_slope_deg, minf(delta * SLOPE_SMOOTHING, 1.0))
	if target != &"unarmed_walk" or not _lib.has_animation(PlayerSlopeClips.clip_name(&"uphill", 30)) or PlayerStairClips.on_staircase(self):
		_slope_clip = &""
		return target
	# stairs report flat treads between their tilted edges, a ramp never does: a slope is a floor that stayed tilted a while
	_slope_tilted_time = 0.0 if absf(floor_slope_deg) < SLOPE_FLAT_DEG else _slope_tilted_time + delta
	var steep := absf(_slope_smoothed) if _slope_tilted_time >= SLOPE_HOLD_TIME or _slope_clip != &"" else 0.0
	if absf(ahead_slope_deg) >= SLOPE_ENTER_DEG: # a ramp seen ahead starts its clip before the feet are on it, and keeps it while it is still ahead
		_slope_clip = PlayerSlopeClips.clip_for(ahead_slope_deg, _slope_clip)
		return _slope_clip
	if _slope_clip == &"" and steep >= SLOPE_ENTER_DEG or _slope_clip != &"" and steep >= SLOPE_EXIT_DEG:
		_slope_clip = PlayerSlopeClips.clip_for(_slope_smoothed, _slope_clip)
		return _slope_clip
	_slope_clip = &""
	return target


## The climb hands the body back: for a moment every clip it starts blends in over at least CLIMB_EXIT_BLEND (a jump off a hang snapped the legs 100 deg in three frames).
const CLIMB_EXIT_BLEND := 0.3
var climb_exit_blend_until_msec := 0: ## arming the window gives the clips started in it the default blend; a slide then sets `climb_exit_blend_time` for a longer one (set the time AFTER the window)
	set(value):
		climb_exit_blend_until_msec = value
		climb_exit_blend_time = CLIMB_EXIT_BLEND
var climb_exit_blend_time := CLIMB_EXIT_BLEND ## the blend the clips started in that window take: a slide asks for a longer one (the body goes from lying to running); back to the default once the window is over


## Adds the generated idle takes and their baked variants to the library (the animation player is stopped meanwhile: a library changed under a playing clip crashed before). Idempotent.
func _setup_generated_idle() -> void:
	if _lib == null or (_idle_variation != null and _idle_variation.ready):
		return
	var was_playing := anim_player.current_animation
	anim_player.stop()
	_idle_variation = PlayerIdleVariation.new()
	if not _idle_variation.setup(_lib, skeleton, _target_humanoid_map):
		push_warning("PlayerBody: the generated idle needs IdleVariationNative and the HY_Idle_Default_v2 clips")
		_idle_variation = null
	if was_playing != &"":
		anim_player.play(was_playing)


func _play_motion(target: StringName, blend_time: float, speed: float = 1.0) -> void:
	if Time.get_ticks_msec() < climb_exit_blend_until_msec:
		blend_time = maxf(blend_time, climb_exit_blend_time)
	else:
		climb_exit_blend_time = CLIMB_EXIT_BLEND
	var from_name := String(anim_player.current_animation)
	var to_name := "moves/" + String(target)
	var sync_phase := -1.0
	if from_name != to_name and (PlayerSlopeClips.is_slope_clip(StringName(from_name.trim_prefix("moves/"))) or PlayerSlopeClips.is_slope_clip(target)):
		# the flat walk and the slope clips all start on the left foot forward; a slope clip holds two strides to the walk's one
		blend_time = maxf(blend_time, SLOPE_BLEND_TIME)
		sync_phase = _stride_phase(from_name, to_name)
	PlayerLocomotionTransitionNative.play(anim_player, target, blend_time) # native: phase-matched crossfade between clips of one gait
	if sync_phase >= 0.0 and String(anim_player.current_animation) == to_name:
		anim_player.seek(sync_phase * anim_player.current_animation_length, true)
	anim_player.speed_scale = speed


## Where in `to_name` the same step of the gait is, given where `from_name` is now; -1 when either clip is not one of the walk/slope cycles.
func _stride_phase(from_name: String, to_name: String) -> float:
	var from_strides := _clip_strides(from_name)
	var to_strides := _clip_strides(to_name)
	var from_length := anim_player.current_animation_length
	if from_strides == 0 or to_strides == 0 or from_length <= 0.0:
		return -1.0
	return fposmod(anim_player.current_animation_position / from_length * from_strides / to_strides, 1.0)


func _clip_strides(clip: String) -> int:
	if PlayerSlopeClips.is_slope_clip(StringName(clip.trim_prefix("moves/"))):
		return 2
	return 1 if clip == "moves/unarmed_walk" else 0

## See SKIN_TEXTURE's doc comment for why this only reapplies MotusMan's own
## diffuse, and only when the mesh's own imported material genuinely has no
## texture of its own - most other catalog characters (x_bot/y_bot
## included) import with either a real texture or an intentional flat
## preview color (Mixamo's "Beta" material), and should be left alone.
func _apply_skin_texture_fallback() -> void:
	if mesh == null or _character_is_avatar:
		return   # (a built character keeps its own skin: character_scene still names the default model, whose texture does not fit its UVs)
	var existing := mesh.get_active_material(0) as BaseMaterial3D
	if existing != null and existing.albedo_texture != null:
		return
	if not character_scene.resource_path.begins_with(MOTUSMAN_MODEL_DIR):
		return
	var material := StandardMaterial3D.new()
	material.albedo_texture = load(SKIN_TEXTURE)
	material.roughness = 0.85
	mesh.material_override = material


func _setup_held_flashlight() -> void:
	var pose_data := _load_flashlight_grip_pose()
	_hand_grip_modifier = HAND_GRIP_MODIFIER.new() as PlayerHandGripModifier
	_hand_grip_modifier.name = &"FlashlightGripModifier"
	# bone_rotations_degrees/attachment_bone are authored against MotusMan's
	# canonical role names (matching BONE_MAP's target-side convention) -
	# resolve_bone_name() translates that to whatever the *current* skeleton
	# actually calls that bone (identity for MotusMan, "mixamorig_"-prefixed
	# for x_bot/y_bot) so the grip pose still lands on the right joint after a runtime skin swap.
	var bone_rotations: Dictionary = pose_data.get("bone_rotations_degrees", {})
	for bone_name: String in bone_rotations:
		var values: Array = bone_rotations[bone_name]
		if values.size() >= 3:
			_hand_grip_modifier.set_bone_rotation(resolve_bone_name(StringName(bone_name)), Vector3(
					float(values[0]), float(values[1]), float(values[2])))
	_hand_grip_modifier.active = false
	skeleton.add_child(_hand_grip_modifier)
	_flashlight_attachment = BoneAttachment3D.new()
	_flashlight_attachment.name = &"FlashlightAttachment"
	_flashlight_attachment.bone_name = resolve_bone_name(StringName(pose_data.get(
			"attachment_bone", pose_data.get("hand", String(FLASHLIGHT_HAND)))))
	skeleton.add_child(_flashlight_attachment)
	_flashlight_model = FLASHLIGHT_MODEL.instantiate() as Node3D
	_flashlight_model.name = &"FlashlightModel"
	var object_scale := float(pose_data.get("object_scale", FLASHLIGHT_MODEL_SCALE))
	_flashlight_model.scale = Vector3.ONE * object_scale
	var position_values: Array = pose_data.get(
			"object_position", pose_data.get("flashlight_position", [0.02, 0.0, 0.0]))
	var rotation_values: Array = pose_data.get(
			"object_rotation_degrees",
			pose_data.get("flashlight_rotation_degrees", [0.0, 0.0, 0.0]))
	if position_values.size() < 3:
		position_values = [0.02, 0.0, 0.0]
	if rotation_values.size() < 3:
		rotation_values = [0.0, 0.0, 0.0]
	_flashlight_model.position = Vector3(
			float(position_values[0]), float(position_values[1]), float(position_values[2]))
	_flashlight_model.rotation_degrees = Vector3(
			float(rotation_values[0]), float(rotation_values[1]), float(rotation_values[2]))
	_flashlight_model.visible = false
	_flashlight_attachment.add_child(_flashlight_model)


func _load_flashlight_grip_pose() -> Dictionary:
	var file := FileAccess.open(FLASHLIGHT_GRIP_POSE_PATH, FileAccess.READ)
	if file == null:
		push_warning("Could not load flashlight grip pose")
		return {}
	var parsed = JSON.parse_string(file.get_as_text())
	if parsed is Dictionary:
		return parsed
	push_warning("Flashlight grip pose is not valid JSON")
	return {}


func set_held_flashlight_visible(enabled: bool) -> void:
	if _flashlight_model != null:
		_flashlight_model.visible = enabled and _equipped_model == null


func set_equipped_item(item: Item) -> void:
	_equipped_item = item
	if _equipped_attachment != null:
		_equipped_attachment.free()
		_equipped_attachment = null
		_equipped_model = null
	if item == null or item.world_scene == null:
		return
	_equipped_attachment = BoneAttachment3D.new()
	_equipped_attachment.name = &"EquippedItemAttachment"
	# item.held_bone is authored as a canonical role name too - see
	# _setup_held_flashlight()'s comment on resolve_bone_name().
	_equipped_attachment.bone_name = resolve_bone_name(item.held_bone)
	skeleton.add_child(_equipped_attachment)
	_equipped_model = item.world_scene.instantiate() as Node3D
	if _equipped_model == null:
		_equipped_attachment.free()
		_equipped_attachment = null
		return
	_equipped_model.name = &"EquippedItemModel"
	_equipped_model.scale = Vector3.ONE * item.held_scale
	_equipped_model.position = item.held_position
	_equipped_model.rotation_degrees = item.held_rotation_degrees
	_equipped_attachment.add_child(_equipped_model)
	if item.held_fit == 3:
		_fit_palm_held_model(item) # (from the hand's own geometry, not the pose: nothing to refit)
	elif item.held_fit != 0:
		_held_fit_pending = true # (and refitted when the character next stands idle)
		_fit_held_model(item)


## Starts a one-shot action that temporarily owns the body animation. An
## optional normalized contact point emits action_contact once, allowing
## gameplay effects to align with the motion without living in this visual
## component. Normal locomotion resumes from animation_finished; jumping can
## interrupt the action and therefore prevent its pending contact.


## Places a held model from the skeleton's pose as it is when called (Item.held_fit 1 firearm, 2 staff; refitted when the character stands idle): the model's grip point goes to the centre of the knuckles, and its axes follow the character's
## (a firearm: the muzzle forward, up up; a staff: its axis up, leaning a little forward). Computed from the skeleton, it fits any rig whatever its bone axes.
## Item.held_fit 3 (palm): a handle or shaft the fingers close round. The item's grip line (the middle of `Item.grip_area` along its axis) lies across the palm on its surface (the axis along the bend of the fingers, so the
## fingers wrap it), `grip_down` along the fingers; all from the rest pose's palm frame, so it fits any rig with finger bones.
func _fit_palm_held_model(item: Item) -> void:
	var frame := PlayerHandHoldIKModifier.palm_frame_rest(skeleton, self)
	if frame.is_empty() or item.grip_axis_dir() == Vector3.ZERO:
		return
	var normal: Vector3 = frame["normal"]
	var fingers: Vector3 = frame["fingers"]
	var bend: Vector3 = frame["bend"]
	if item.grip_tilt_degrees != 0.0: # (the item turned about the palm's normal: the shaft lies diagonally across the palm)
		var tilt := Basis(normal, deg_to_rad(item.grip_tilt_degrees))
		bend = tilt * bend
		fingers = tilt * fingers
	var model_axis := item.grip_axis_dir()
	var model_down := item.grip_down_dir()
	var model_basis := Basis(model_axis, model_down, model_axis.cross(model_down))
	var local_basis := Basis(bend, fingers, bend.cross(fingers)) * model_basis.inverse()
	var center: Vector3 = (frame["surface"] as Vector3) + normal * (item.grip_thickness() + PlayerHandHoldIKModifier.PALM_GAP + item.grip_palm_room()) + fingers * PlayerHandHoldIKModifier.PALM_SHIFT
	_equipped_model.basis = local_basis * item.held_scale
	_equipped_model.position = center - local_basis * (item.grip_hand_point() * item.held_scale)


## Where the held model of `item` sits in the hand bone's frame (scale included), worked out from the item's data alone, without the model being on the hand: what the hands aim a reach at, so that the item is
## already where the hand holds it when it is taken. Items fitted by hand (`held_fit` 0: the ball, the stone) and by the palm (`held_fit` 3: a handle, a bar); IDENTITY for the others.
func held_model_in_hand(item: Item) -> Transform3D:
	if item.held_fit == 0:
		return Transform3D(Basis.from_euler(item.held_rotation_degrees * (PI / 180.0)).scaled(Vector3.ONE * item.held_scale), item.held_position)
	if item.held_fit != 3 or item.grip_axis_dir() == Vector3.ZERO:
		return Transform3D.IDENTITY
	var frame := PlayerHandHoldIKModifier.palm_frame_rest(skeleton, self)
	if frame.is_empty():
		return Transform3D.IDENTITY
	var normal: Vector3 = frame["normal"]
	var fingers: Vector3 = frame["fingers"]
	var bend: Vector3 = frame["bend"]
	if item.grip_tilt_degrees != 0.0:
		var tilt := Basis(normal, deg_to_rad(item.grip_tilt_degrees))
		bend = tilt * bend
		fingers = tilt * fingers
	var model_axis := item.grip_axis_dir()
	var model_down := item.grip_down_dir()
	var model_basis := Basis(model_axis, model_down, model_axis.cross(model_down))
	var local_basis := Basis(bend, fingers, bend.cross(fingers)) * model_basis.inverse()
	var center: Vector3 = (frame["surface"] as Vector3) + normal * (item.grip_thickness() + PlayerHandHoldIKModifier.PALM_GAP + item.grip_palm_room()) + fingers * PlayerHandHoldIKModifier.PALM_SHIFT
	return Transform3D(local_basis * item.held_scale, center - local_basis * (item.grip_hand_point() * item.held_scale))


func _fit_held_model(item: Item) -> void:
	var hand := skeleton.find_bone(_equipped_attachment.bone_name)
	if hand < 0:
		return
	var rest_hand: Transform3D = skeleton.get_bone_global_pose(hand)
	rest_hand.basis = rest_hand.basis.orthonormalized()
	var knuckle_sum := Vector3.ZERO
	var knuckle_count := 0
	for child in skeleton.get_bone_children(hand):
		var child_name := skeleton.get_bone_name(child).to_lower()
		for finger in ["index", "middle", "ring", "pinky"]:
			if child_name.contains(finger):
				knuckle_sum += skeleton.get_bone_global_pose(child).origin
				knuckle_count += 1
				break
	var knuckles := rest_hand.origin + rest_hand.basis.y * 0.09 # (no finger bones: a hand length down the bone)
	if knuckle_count > 0:
		knuckles = knuckle_sum / float(knuckle_count)
		knuckles += (knuckles - rest_hand.origin).normalized() * 0.03 # (a little towards the fingers: the handle goes through the curled fingers)
	var to_skeleton := skeleton.global_transform.basis.orthonormalized().inverse()
	var forward: Vector3 = (to_skeleton * global_transform.basis.z).normalized() # (the body node faces its +Z: the character's forward)
	var up: Vector3 = (to_skeleton * Vector3.UP).normalized()
	var wanted := Basis.IDENTITY
	if item.held_fit == 2: # staff: the model's Z axis up, tilted 12 degrees forward
		var axis := (-up * cos(deg_to_rad(12.0)) + forward * sin(deg_to_rad(12.0))).normalized() # (the leather end of the model, +Z, points down: the stick stands in the fist with its long end up)
		var side := axis.cross(forward).normalized()
		wanted = Basis(side, axis.cross(side).normalized(), axis)
	else: # firearm: model -Z forward, +Y up
		var y_axis := up
		var z_axis := -forward
		var x_axis := y_axis.cross(z_axis).normalized()
		wanted = Basis(x_axis, z_axis.cross(x_axis).normalized(), z_axis)
	var local_basis := rest_hand.basis.inverse() * wanted
	_equipped_model.basis = local_basis * item.held_scale
	_equipped_model.position = rest_hand.affine_inverse() * knuckles - local_basis * (item.grip_point() * item.held_scale)
func play_action_animation(animation_name: StringName, speed: float = 1.0,
		blend_time: float = 0.12, contact_ratio: float = -1.0) -> bool:
	if _action_animation != &"" or not _lib.has_animation(animation_name):
		return false
	var animation := _lib.get_animation(animation_name)
	if animation.loop_mode != Animation.LOOP_NONE:
		return false
	_debug_preview_active = false
	_action_animation = StringName("moves/" + String(animation_name))
	_action_contact_ratio = clampf(contact_ratio, 0.0, 1.0) if contact_ratio >= 0.0 else -1.0
	_action_contact_emitted = false
	_play_motion(animation_name, blend_time, speed)
	return true


func _on_animation_finished(animation_name: StringName) -> void:
	if animation_name == _action_animation:
		_action_animation = &""
		_action_contact_ratio = -1.0
		_action_contact_emitted = false
		action_finished.emit(animation_name)


func is_action_active() -> bool:
	return _action_animation != &""


## Every clip the debug menu's animation preview can play, grouped for display: gameplay aliases
## first, then native MotusMan refs, then raw UAL clips (dictionary order keeps the first group).
func get_animation_groups() -> Dictionary:
	var gameplay_group: Array[StringName] = []
	for key: StringName in UAL_GAMEPLAY_CLIPS:
		gameplay_group.append(key)
	for key: StringName in UAL2_GAMEPLAY_CLIPS:
		gameplay_group.append(key)
	var native_group: Array[StringName] = []
	for key: StringName in CLIPS:
		native_group.append(key)
	var ual_group: Array[StringName] = []
	for clip_name: String in UAL_EXTRA_CLIPS:
		ual_group.append(StringName(clip_name))
	var ual2_group: Array[StringName] = []
	for clip_name: String in UAL2_EXTRA_CLIPS:
		ual2_group.append(StringName(clip_name))
	return {
		&"Gameplay - Unarmed": gameplay_group,
		&"MotusMan References": native_group,
		&"Universal Animation Library": ual_group,
		&"Universal Animation Library 2": ual2_group,
	}


## Resolves a local gameplay alias to the untouched UAL clip it was baked
## from. Native MotusMan references return an empty name because there is no
## equivalent animation on the UAL comparison model.
func get_animation_source_clip(anim_name: StringName) -> StringName:
	if UAL_GAMEPLAY_CLIPS.has(anim_name):
		return UAL_GAMEPLAY_CLIPS[anim_name]
	if UAL2_GAMEPLAY_CLIPS.has(anim_name):
		return UAL2_GAMEPLAY_CLIPS[anim_name]
	if String(anim_name) in UAL_EXTRA_CLIPS:
		return anim_name
	if String(anim_name) in UAL2_EXTRA_CLIPS:
		return anim_name
	return &""


func get_animation_source_pack(anim_name: StringName) -> StringName:
	if UAL_GAMEPLAY_CLIPS.has(anim_name) or String(anim_name) in UAL_EXTRA_CLIPS:
		return &"ual1"
	if UAL2_GAMEPLAY_CLIPS.has(anim_name) or String(anim_name) in UAL2_EXTRA_CLIPS:
		return &"ual2"
	return &""


## Makes sure an extra clip of the animation packs (UAL_EXTRA_CLIPS / UAL2_EXTRA_CLIPS: OverhandThrow, Melee_Hook, Walk_Carry...) is in the motion library, retargeted on first use, so
## play_action_animation() can play it. False when the clip is not one of them.
func ensure_clip(anim_name: StringName) -> bool:
	if _lib.has_animation(anim_name):
		return true
	var in_ual2 := String(anim_name) in UAL2_EXTRA_CLIPS
	if not in_ual2 and String(anim_name) not in UAL_EXTRA_CLIPS:
		return false
	var retargeted: Animation = _retarget_clip(UAL2_PATH if in_ual2 else UAL_PATH, anim_name, _held_pose)
	if retargeted == null:
		return false
	if anim_name in IN_PLACE_EXTRA_CLIPS:
		_flatten_hips_travel(retargeted)
	_lib.add_animation(anim_name, retargeted)
	return true


## Some extra clips carry the body forward (a throw's step and lunge, about 1 m) in the hips track: played on the capsule that is a visual body sliding out of it (through a table, a wall), so the
## horizontal hips travel is taken out (the height stays): the body throws in place.
func _flatten_hips_travel(p_anim: Animation) -> void:
	var hips_name := String(resolve_bone_name(&"Hips"))
	for track in p_anim.get_track_count():
		if p_anim.track_get_type(track) != Animation.TYPE_POSITION_3D:
			continue
		var track_path := String(p_anim.track_get_path(track))
		if not (track_path.ends_with(":" + hips_name) or track_path.ends_with(":root") or track_path.ends_with(":Root")): # (the travel is in the hips or in the root bone, depending on the pack)
			continue
		if p_anim.track_get_key_count(track) == 0:
			continue
		var start: Vector3 = p_anim.track_get_key_value(track, 0)
		for key in p_anim.track_get_key_count(track):
			var value: Vector3 = p_anim.track_get_key_value(track, key)
			p_anim.track_set_key_value(track, key, Vector3(start.x, value.y, start.z))


## Debug menu only: play a clip once directly, bypassing update_motion.
## UAL_EXTRA_CLIPS retarget on demand into their own library to avoid crossfade mutation segfaults.
func play_debug_anim(anim_name: StringName, blend_time: float = 0.2) -> void:
	if not _lib.has_animation(anim_name) and (String(anim_name) in UAL_EXTRA_CLIPS
			or String(anim_name) in UAL2_EXTRA_CLIPS):
		anim_player.stop()
		var source_path := UAL2_PATH if String(anim_name) in UAL2_EXTRA_CLIPS else UAL_PATH
		_lib.add_animation(anim_name, _retarget_clip(source_path, anim_name, _held_pose))
	anim_player.play("moves/" + anim_name, blend_time)
	anim_player.speed_scale = 1.0
	_debug_preview_active = true


## Ends a turn-in-place clip at once (a key was pressed, or the player left the ground): the locomotion takes over instead of waiting for it.
func stop_turn_action() -> void:
	if _action_animation == &"moves/unarmed_turn_left" or _action_animation == &"moves/unarmed_turn_right":
		_action_animation = &""


## Ends a one-shot action clip at once (the locomotion takes over instead of waiting for it to finish).
func stop_action(animation_name: StringName) -> void:
	if _action_animation == StringName("moves/" + String(animation_name)):
		_action_animation = &""


## The foot IK is switched off while the roll plays: it plants feet on the ground under a body that is upside down, and the legs flipped 90-175 degrees in one frame
## (found by tests/manual/locomotion/transition_snap_lab.gd: the clip itself turns 26-31 degrees there). It starts again clean afterwards.
func _foot_ik_follow_roll(delta: float) -> void:
	if _foot_ik == null:
		return
	var rolling := _action_animation == &"moves/unarmed_roll"
	_foot_ik_fade = move_toward(_foot_ik_fade, 0.0 if rolling else 1.0, delta / (ROLL_IK_FADE_OUT if rolling else ROLL_IK_FADE_IN))
	# the skeleton blends the modifier's result with its input pose by `influence`: the foot IK fades out and in with no cliff
	_foot_ik.influence = _foot_ik_fade

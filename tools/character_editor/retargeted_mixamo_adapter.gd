class_name RetargetedMixamoAdapter
extends CharacterAdapter

## For Mixamo characters whose skeleton uses a numbered rig prefix
## ("mixamorig7_" for Ch08, "mixamorig5_" for Ch10 - Mixamo increments this
## per download to avoid bone-name collisions when multiple characters share
## a scene) instead of the plain "mixamorig_" MixamoCharacterAdapter's
## characters share. That numbering means action_adventure_pack's clips
## need a bone-name-prefix swap (not a straight copy) to play here, and
## Human Basic Motions FREE (a genuinely different skeleton) needs the full
## HumanoidRetargeter - see UniversalAnimationPools, which every editor-tool
## adapter pulls both pools from.
##
## Ch15_nonPBR turned out to use the plain "mixamorig_" prefix after all
## (verified by inspection, not assumed) - it belongs in
## MixamoCharacterAdapter/MIXAMO_CHARACTERS instead, not here.
##
## Baked per-character-instance rather than once and reused: even though
## e.g. two different characters might share the same numbered prefix by
## coincidence, their rest-pose proportions can still differ, and the
## retarget math reads each target skeleton's own rest transforms live
## while baking.

var _anim_player: AnimationPlayer


static func create(parent: Node3D, at_position: Vector3, model_path: String,
		character_display_name: String, bone_prefix: String) -> RetargetedMixamoAdapter:
	var instance: Node3D = (load(model_path) as PackedScene).instantiate()
	instance.position = at_position
	parent.add_child(instance)
	var adapter := RetargetedMixamoAdapter.new()
	adapter._bind(instance, character_display_name, bone_prefix)
	adapter.model_path = model_path
	return adapter


func _bind(instance: Node3D, character_display_name: String, bone_prefix: String) -> void:
	node = instance
	skeleton = instance.get_node(^"Skeleton3D")
	meshes = []
	for child in skeleton.get_children():
		if child is MeshInstance3D:
			meshes.append(child)
	mesh = meshes[0] if not meshes.is_empty() else null
	_anim_player = instance.get_node(^"AnimationPlayer")
	anim_player = _anim_player
	supports_held_object = true
	supports_comparison = false
	display_name = character_display_name
	UniversalAnimationPools.build_action_pack_library(skeleton, _anim_player, bone_prefix)
	UniversalAnimationPools.build_human_basic_motions_library(skeleton, _anim_player, bone_prefix)


func get_animation_groups() -> Dictionary:
	return UniversalAnimationPools.groups()


func play_debug_anim(anim_name: StringName, blend_time: float = 0.2) -> void:
	UniversalAnimationPools.try_play(_anim_player, anim_name, blend_time)


## Human Basic Motions FREE onto a numbered-prefix Mixamo skeleton (native: HumanoidRigMap).
static func _bone_map_config(bone_prefix: String) -> HumanoidBoneMapConfig:
	return HumanoidRigMap.mixamo_bone_map_config(bone_prefix)

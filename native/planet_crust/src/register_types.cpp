#include "editor_plugins_native.h"
#include <godot_cpp/classes/editor_plugin_registration.hpp>
#include "character_editor_adapters_native.h"
#include "character_editor_autorigger_native.h"
#include "character_editor_native.h"
#include "character_editor_leaves_native.h"
#include "perf_probe_native.h"
#include "flora_meshes_native.h"
#include "climb_balance_native.h"
#include "climb_feet_native.h"
#include "climb_grip_native.h"
#include "climb_hang_native.h"
#include "climb_rope_sim_native.h"
#include "climb_shuffle_native.h"
#include "gvhmr_clip_ops_native.h"
#include "procedural_walk_native.h"
#include "knee_corrective_native.h"
#include "arm_clearance_native.h"
#include "pose_search_native.h"
#include "idle_variation_native.h"
#include "climb_wall_native.h"
#include "climb_motion_native.h"
#include "climb_states_native.h"
#include "climb_overhead_native.h"
#include "climb_probe_native.h"
#include "hair_sway_native.h"
#include "hair_sim_native.h"
#include "human_hair_native.h"
#include "human_brows_native.h"
#include "human_eyes_native.h"
#include "human_body_hair_native.h"
#include "human_rig_native.h"
#include "hand_contact_native.h"
#include "item_surface_native.h"
#include "grip_logic_native.h"
#include "hand_pose_native.h"
#include "thumb_pose_native.h"
#include "species_generator_native.h"
#include "species_registry_native.h"
#include "tree_archetypes_native.h"
#include "tree_genome_native.h"
#include "plant_species_native.h"
#include "register_types.h"

#include "sky3d_native.h"

#include "plant_flora_tools_native.h"
#include "planet_crust_native.h"
#include "planet_map_ui_native.h"
#include "planet_menu_native.h"
#include "planet_menu_native.h"
#include "planet_map_globe_native.h"
#include "planet_map_support_native.h"
#include "planet_map_support_native.h"
#include "planet_map_support_native.h"
#include "planet_map_support_native.h"
#include "universe_native.h"
#include "universe_native.h"
#include "universe_native.h"
#include "planet_sky_nodes_native.h"
#include "planet_sky_nodes_native.h"
#include "planet_prints_native.h"
#include "planet_prints_native.h"
#include "planet_prints_native.h"
#include "planet_recorder_native.h"
#include "planet_recorder_native.h"
#include "planet_atmosphere_native.h"
#include "planet_fauna_native.h"
#include "planet_world_native.h"
#include "planet_chart_native.h"
#include "planet_surface_script_native.h"
#include "planet_tile_native.h"
#include "planet_scatter_script_native.h"
#include "planet_turf_native.h"
#include "planet_render_native.h"
#include "planet_render_native.h"
#include "planet_ground_bake_native.h"
#include "planet_log_native.h"
#include "planet_log_native.h"
#include "planet_sway_native.h"
#include "planet_nodes_native.h"
#include "planet_nodes_native.h"
#include "planet_nodes_native.h"
#include "planet_nodes_native.h"
#include "planet_nodes_native.h"
#include "planet_nodes_native.h"
#include "planet_noise_native.h"
#include "planet_weather_native.h"
#include "planet_drainage_script_native.h"
#include "planet_drainage_script_native.h"
#include "planet_climate_native.h"
#include "planet_climate_native.h"
#include "planet_rock_native.h"
#include "planet_frame_native.h"
#include "planet_sky_native.h"
#include "planet_sky_native.h"
#include "planet_sky_native.h"
#include "planet_star_native.h"
#include "planet_star_native.h"
#include "planet_star_native.h"
#include "planet_tectonics_native.h"
#include "planet_clock_native.h"
#include "planet_settings_native.h"
#include "planet_drainage_native.h"
#include "planet_imprint_native.h"
#include "planet_seasons_native.h"
#include "plant_mesh_native.h"
#include "plant_sway_native.h"
#include "planet_scatter_native.h"
#include "planet_surface_native.h"
#include "planet_water_native.h"
#include "planet_map_native.h"
#include "foot_ik_native.h"
#include "foot_ik_helpers_native.h"
#include "player_stair_controller_native.h"
#include "player_body_pose_math_native.h"
#include "player_locomotion_transition_native.h"
#include "player_stair_clips_native.h"
#include "player_ledge_nudge_native.h"
#include "foot_ik_v2_install_native.h"
#include "hand_elbow_native.h"
#include "ledge_hand_modifier_native.h"
#include "player_balance_native.h"
#include "climb_rope_swing_native.h"
#include "hand_hold_ik_native.h"
#include "humanoid_retargeter_native.h"
#include "player_body_native.h"
#include "player_native.h"
#include "player_modifiers_native.h"
#include "player_pose_native.h"
#include "player_slope_clips_native.h"
#include "player_cosmetics_native.h"
#include "item_collider_native.h"
#include "player_ragdoll_native.h"
#include "player_item_hands_native.h"
#include "enemies_native.h"
#include "enemy_native.h"
#include "gvhmr_pack_native.h"
#include "character_store_native.h"
#include "cloth_setup_native.h"
#include "human_avatar_native.h"
#include "character_catalog_native.h"
#include "ui_panels_native.h"
#include "graphics_native.h"
#include "components_native.h"
#include "mesh_builder_native.h"
#include "planet_support_native.h"
#include "enemy_arena_native.h"
#include "outfit_fit_math_native.h"
#include "outfit_fit_view_native.h"
#include "outfit_fit_solver_native.h"
#include "outfit_fit_editor_native.h"
#include "character_creator_native.h"
#include "lab_voxel_ground_native.h"
#include "voxel_demos_native.h"
#include "gpu_cloth_native.h"
#include "tool_trace_native.h"
#include "tool_nodes_native.h"
#include "register_labs.h"
#include "tool_viewers_native.h"
#include "human_body_lab_native.h"
#include "planet_ik_soak_native.h"
#include "planet_lab_native.h"
#include "human_lab_cloth_native.h"
#include "human_lab_face_native.h"
#include "human_lab_hair_native.h"
#include "human_lab_random_native.h"
#include "human_lab_skin_native.h"
#include "human_lab_tools_native.h"
#include "rig_map_native.h"
#include "flat_world_native.h"
#include "flat_world_level_native.h"
#include "bakers_native.h"
#include "unreal_mixamo_native.h"
#include "hud_native.h"
#include "zombie_appearance_native.h"
#include "enemy_spawners_native.h"
#include "humanoid_actor_native.h"
#include "npc_native.h"
#include "game_items_native.h"
#include "pistol_weapon_native.h"
#include "player_idle_motion_native.h"
#include "climb_clips_native.h"
#include "foot_ik_recorder_native.h"
#include "player_climb_native.h"
#include "climb_faces_native.h"
#include "climb_props_native.h"

void register_climb_probe_face();
#include "player_temp_walk_native.h"
#include "player_walk_pace_native.h"
#include "foot_ik_ledge_native.h"
#include "foot_ik_core_native.h"
#include "foot_ik_modifier_native.h"
#include "lab_climb_section_native.h"
#include "lab_foot_probe_native.h"
#include "lab_general_playground_native.h"
#include "lab_ik_tune_panel_native.h"
#include "lab_ik_tune_state.h"
#include "lab_station_native.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/defs.hpp>
#include <godot_cpp/godot.hpp>

using namespace godot;

void initialize_planet_crust_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) { // the editor's plugins (they need the scene level's classes, registered below)
		GDREGISTER_INTERNAL_CLASS(GpuClothColliderGizmo);
		GDREGISTER_INTERNAL_CLASS(GpuClothSolverGizmo);
		GDREGISTER_INTERNAL_CLASS(GpuClothEditorPlugin);
		GDREGISTER_INTERNAL_CLASS(McpBridgeDebugger);
		GDREGISTER_INTERNAL_CLASS(McpBridgePlugin);
		EditorPlugins::add_by_type<GpuClothEditorPlugin>();
		EditorPlugins::add_by_type<McpBridgePlugin>();
		return;
	}
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	GDREGISTER_CLASS(PlantSpecies);
	GDREGISTER_CLASS(ClimbProbeNative);
	GDREGISTER_CLASS(ClimbGripNative);
	GDREGISTER_CLASS(ClimbMotionNative);
	GDREGISTER_CLASS(ClimbShuffleNative);
	GDREGISTER_CLASS(ClimbFeetNative);
	GDREGISTER_CLASS(ClimbHangNative);
	GDREGISTER_CLASS(GvhmrClipOpsNative);
	GDREGISTER_CLASS(ProceduralWalkNative);
	GDREGISTER_CLASS(KneeCorrective);
	GDREGISTER_CLASS(IdleVariationNative);
	GDREGISTER_CLASS(ClimbBalanceNative);
	GDREGISTER_CLASS(ClimbOverheadNative);
	GDREGISTER_CLASS(ClimbRopeSimNative);
	GDREGISTER_CLASS(ClimbWallNative);
	GDREGISTER_CLASS(ClimbStatesNative);
	GDREGISTER_CLASS(TreeGenome);
	GDREGISTER_CLASS(TreeArchetypes);
	GDREGISTER_CLASS(SpeciesGenerator);
	GDREGISTER_CLASS(PlantMeshes);
	GDREGISTER_CLASS(FloraMeshes);
	GDREGISTER_RUNTIME_CLASS(HairSway); // (no spring running in the editor, writing `sway` on hair of an edited scene)
	GDREGISTER_RUNTIME_CLASS(HairSim); // (the hair simulation, runtime only)
	GDREGISTER_CLASS(HumanHairBody);
	GDREGISTER_CLASS(HumanHair);
	GDREGISTER_CLASS(HumanBodyHair);
	GDREGISTER_CLASS(HumanBrows);
	GDREGISTER_CLASS(HumanEyes);
	GDREGISTER_CLASS(HumanRig);
	GDREGISTER_CLASS(ArmClearance);
	GDREGISTER_CLASS(PoseSearchDatabase);
	GDREGISTER_CLASS(MotionMatcher);
	GDREGISTER_CLASS(HandContactNative);
	GDREGISTER_CLASS(ItemSurfaceNative);
	GDREGISTER_CLASS(GripLogicNative);
	GDREGISTER_CLASS(HandPoseNative);
	GDREGISTER_CLASS(ThumbPoseNative);
	GDREGISTER_CLASS(SpeciesRegistry);
	GDREGISTER_CLASS(PlanetCrustNative);
	GDREGISTER_CLASS(PerfProbe);
	GDREGISTER_CLASS(PlanetMap);
	GDREGISTER_CLASS(UniverseStartMenu);
	GDREGISTER_CLASS(PlanetMenu);
	GDREGISTER_CLASS(PlanetMapGlobe);
	GDREGISTER_CLASS(PlanetMapTimeBar);
	GDREGISTER_CLASS(PlanetMapOverlay);
	GDREGISTER_CLASS(PlanetMapTiles);
	GDREGISTER_CLASS(PlanetMapCache);
	GDREGISTER_CLASS(PlanetMapLabels);
	GDREGISTER_CLASS(UniverseSettings);
	GDREGISTER_CLASS(UniverseSave);
	GDREGISTER_CLASS(PlanetCloudShell);
	GDREGISTER_CLASS(PlanetTerrainShade);
	GDREGISTER_CLASS(PlanetAtmosphere);
	GDREGISTER_CLASS(PlanetFauna);
	GDREGISTER_CLASS(PlanetImpostors);
	GDREGISTER_CLASS(PlanetFootprints);
	GDREGISTER_CLASS(PlanetImprinter);
	GDREGISTER_CLASS(PlanetDents);
	GDREGISTER_CLASS(PlanetRecorder);
	GDREGISTER_CLASS(PlanetRecorderLogger);
	GDREGISTER_CLASS(PlanetWorld);
	GDREGISTER_CLASS(PlanetChart);
	GDREGISTER_CLASS(PlanetSurface);
	GDREGISTER_CLASS(PlanetTile);
	GDREGISTER_CLASS(PlanetScatter);
	GDREGISTER_CLASS(PlanetTurf);
	GDREGISTER_CLASS(PlanetSunGlow);
	GDREGISTER_CLASS(PlanetCloudGpu);
	GDREGISTER_CLASS(PlanetGroundBake);
	GDREGISTER_CLASS(PlanetChartProfile);
	GDREGISTER_CLASS(PlanetMapLog);
	GDREGISTER_CLASS(PlanetSway);
	GDREGISTER_CLASS(PlanetSwayTree);
	GDREGISTER_CLASS(PlanetMotes);
	GDREGISTER_CLASS(PlanetDust);
	GDREGISTER_CLASS(PlanetShells);
	GDREGISTER_CLASS(PlanetUndergrowth);
	GDREGISTER_CLASS(PlanetCrustGuard);
	GDREGISTER_CLASS(PlanetNoise);
	GDREGISTER_CLASS(PlanetWeather);
	GDREGISTER_CLASS(PlanetDrainageCache);
	GDREGISTER_CLASS(PlanetDrainage);
	GDREGISTER_CLASS(PlanetClimate);
	GDREGISTER_CLASS(PlanetSeasons);
	GDREGISTER_CLASS(PlanetRock);
	GDREGISTER_CLASS(PlanetFrame);
	GDREGISTER_CLASS(PlanetAir);
	GDREGISTER_CLASS(PlanetTides);
	GDREGISTER_CLASS(PlanetMoon);
	GDREGISTER_CLASS(StarSystem);
	GDREGISTER_CLASS(StarLight);
	GDREGISTER_CLASS(Star);
	GDREGISTER_CLASS(PlanetTectonics);
	GDREGISTER_CLASS(PlanetClock);
	GDREGISTER_CLASS(PlanetSettings);
	GDREGISTER_CLASS(PlanetDrainageNative);
	GDREGISTER_CLASS(PlanetImprintNative);
	GDREGISTER_CLASS(PlanetSeasonsNative);
	GDREGISTER_CLASS(PlantMeshNative);
	GDREGISTER_CLASS(PlantSwayNative);
	GDREGISTER_CLASS(PlanetScatterNative);
	GDREGISTER_CLASS(PlanetSurfaceNative);
	GDREGISTER_CLASS(PlanetWaterNative);
	GDREGISTER_CLASS(PlanetMapNative);
	GDREGISTER_CLASS(FootIKV2Native);
	GDREGISTER_CLASS(FootIKV2LimiterNative);
	GDREGISTER_CLASS(FootIKV2StepperNative);
	GDREGISTER_CLASS(LabFootProbe);
	GDREGISTER_CLASS(LabTeleportPad);
	GDREGISTER_CLASS(LabJointFlash);
	GDREGISTER_CLASS(LabStunCourse);
	GDREGISTER_CLASS(LabDummyStation);
	GDREGISTER_CLASS(LabDummyDrops);
	GDREGISTER_CLASS(LabHitReactions);
	GDREGISTER_RUNTIME_CLASS(LabClimbSection); // (in a scene: nothing of it runs in the editor)
	GDREGISTER_CLASS(LabIkTunePanel);
	GDREGISTER_RUNTIME_CLASS(LabGeneralPlayground);
	GDREGISTER_CLASS(FootIKV2LockNative);
	GDREGISTER_CLASS(FootIKV2BodySmootherNative);
	GDREGISTER_CLASS(FootIKV2GroundFilterNative);
	GDREGISTER_CLASS(FootIKV2KneeHintNative);
	GDREGISTER_CLASS(PlayerStairControllerNative);
	GDREGISTER_CLASS(PlayerBodyPoseMathNative);
	GDREGISTER_CLASS(PlayerLocomotionTransitionNative);
	GDREGISTER_CLASS(PlayerStairClips);
	GDREGISTER_CLASS(PlayerLedgeNudgeNative);
	GDREGISTER_CLASS(FootIKV2InstallNative);
	GDREGISTER_CLASS(HandElbowNative);
	GDREGISTER_CLASS(PlayerHandHoldIKModifier);
	GDREGISTER_CLASS(HumanoidBoneMapConfig);
	GDREGISTER_CLASS(HumanoidRetargeter);
	GDREGISTER_CLASS(UniversalAnimationPools);
	GDREGISTER_CLASS(PlayerDirectionalLocomotionLibrary);
	GDREGISTER_CLASS(PlayerBody);
	GDREGISTER_CLASS(Player);
	GDREGISTER_CLASS(PlayerHandGripModifier);
	GDREGISTER_CLASS(PlayerTorchArmModifier);
	GDREGISTER_CLASS(PlayerStaggerModifier);
	GDREGISTER_CLASS(PlayerInertiaLeanModifier);
	GDREGISTER_CLASS(PlayerLookPoseModifier);
	GDREGISTER_CLASS(PlayerGetUpModifier);
	GDREGISTER_CLASS(PlayerTempWalk);
	GDREGISTER_CLASS(PlayerSlopeClips);
	GDREGISTER_CLASS(PlayerBodyCosmetics);
	GDREGISTER_CLASS(PlayerSkeletonDebugVisualizer);
	GDREGISTER_CLASS(ItemCollider);
	GDREGISTER_CLASS(PlayerRagdoll);
	GDREGISTER_CLASS(PlayerItemHands);
	GDREGISTER_CLASS(DamageInfo);
	GDREGISTER_CLASS(WeaponStats);
	GDREGISTER_CLASS(GripArea);
	GDREGISTER_CLASS(Item);
	GDREGISTER_CLASS(Health);
	GDREGISTER_CLASS(Inventory);
	GDREGISTER_CLASS(Interactable);
	GDREGISTER_CLASS(ItemPickup);
	GDREGISTER_CLASS(MeleeWeapon);
	GDREGISTER_CLASS(AttackDef);
	GDREGISTER_CLASS(EnemyDef);
	GDREGISTER_CLASS(EnemyNoise);
	GDREGISTER_CLASS(BloodDecal);
	GDREGISTER_CLASS(EnemyProjectile);
	GDREGISTER_CLASS(EnemyVisual);
	GDREGISTER_CLASS(Enemy);
	GDREGISTER_CLASS(EnemyFactory);
	GDREGISTER_CLASS(Perception);
	GDREGISTER_CLASS(HairStyleStore);
	GDREGISTER_CLASS(CharacterStore);
	GDREGISTER_CLASS(ClothSetup);
	GDREGISTER_CLASS(CharacterCatalog);
	GDREGISTER_CLASS(SettingsMenu);
	GDREGISTER_CLASS(GraphicsLook);
	GDREGISTER_CLASS(MotionBlurEffect);
	GDREGISTER_CLASS(GraphicsSettingsService);
	GDREGISTER_CLASS(PlayerProfileService);
	GDREGISTER_CLASS(FlickerOmniLight);
	GDREGISTER_CLASS(FlickerSpotLight);
	GDREGISTER_CLASS(Note);
	GDREGISTER_CLASS(ItemCatalog);
	GDREGISTER_CLASS(ObjectDefinition);
	GDREGISTER_CLASS(ObjectCatalog);
	GDREGISTER_CLASS(DamageHitEffect);
	GDREGISTER_CLASS(Door);
	GDREGISTER_CLASS(TargetDummy);
	GDREGISTER_CLASS(AnimationStation);
	GDREGISTER_CLASS(NavBake);
	GDREGISTER_CLASS(TitleScreen);
	GDREGISTER_CLASS(CeilingTileGrid);
	GDREGISTER_CLASS(DebugMirror);
	GDREGISTER_CLASS(RoomRecord);
	GDREGISTER_CLASS(ConnectionRecord);
	GDREGISTER_CLASS(ProceduralRoomGenerator);
	GDREGISTER_CLASS(MeshBuilder);
	GDREGISTER_CLASS(WorldWind);
	GDREGISTER_CLASS(WorldSettings);
	GDREGISTER_CLASS(WorldClouds);
	GDREGISTER_CLASS(RainEffect);
	GDREGISTER_CLASS(WorldWeather);
	GDREGISTER_CLASS(WaterSplash);
	GDREGISTER_CLASS(WorldAmbience);
	GDREGISTER_CLASS(WorldSwim);
	GDREGISTER_CLASS(PlanetSwim);
	GDREGISTER_CLASS(WorldRivers);
	GDREGISTER_CLASS(TerrainNoise);
	GDREGISTER_CLASS(WaterCalmMap);
	GDREGISTER_CLASS(WorldWater);
	GDREGISTER_CLASS(Campfire);
	GDREGISTER_CLASS(WaterfallMist);
	GDREGISTER_CLASS(WorldStructures);
	GDREGISTER_CLASS(WorldScatter);
	GDREGISTER_CLASS(TerrainChunk);
	GDREGISTER_CLASS(WorldGenerator);
	GDREGISTER_CLASS(SkyDome);
	GDREGISTER_CLASS(TimeOfDay);
	GDREGISTER_CLASS(Sky3D);
	GDREGISTER_CLASS(WorldAtmosphere);
	GDREGISTER_CLASS(FaunaAnimal);
	GDREGISTER_CLASS(WorldFauna);
	GDREGISTER_CLASS(WorldLife);
	GDREGISTER_CLASS(WorldFootprints);
	GDREGISTER_CLASS(ProceduralWorld);
	GDREGISTER_CLASS(ProceduralWorldMenu);
	GDREGISTER_CLASS(ProceduralWorldLevel);
	GDREGISTER_CLASS(EnemyArena);
	GDREGISTER_CLASS(HumanoidRigMap);
	GDREGISTER_CLASS(OutfitFitGeometry);
	GDREGISTER_CLASS(OutfitFitGridSampler);
	GDREGISTER_CLASS(OutfitFitProfileCodec);
	GDREGISTER_CLASS(OutfitFitVisualization);
	GDREGISTER_CLASS(OutfitFitBodyOcclusion);
	GDREGISTER_CLASS(OutfitFitPresentation);
	GDREGISTER_CLASS(OutfitFitComponents);
	GDREGISTER_CLASS(OutfitFitLayers);
	GDREGISTER_CLASS(OutfitFitSolver);
	GDREGISTER_CLASS(OutfitFitLimbAligner);
	GDREGISTER_CLASS(OutfitFitEditor);
	GDREGISTER_CLASS(OutfitFitComparison);
	GDREGISTER_CLASS(OutfitFitFreeCamera);
	GDREGISTER_CLASS(CharacterCreator);
	GDREGISTER_CLASS(HumanLabTools);
	GDREGISTER_CLASS(HumanLabFace);
	GDREGISTER_CLASS(HumanLabHair);
	GDREGISTER_CLASS(HumanLabCloth);
	GDREGISTER_CLASS(HumanLabRandom);
	GDREGISTER_CLASS(HumanLabSkin);
	GDREGISTER_CLASS(HumanBodyLab);
	GDREGISTER_CLASS(ClothPoseTap);
	GDREGISTER_CLASS(GPUClothCollider);
	GDREGISTER_CLASS(GPUClothSolver);
	register_gpu_cloth_release();
	GDREGISTER_CLASS(MeshPenetrationGeometry);
	GDREGISTER_CLASS(CharacterImportMaterialFixups);
	GDREGISTER_CLASS(CharacterAnimationPackage);
	GDREGISTER_CLASS(CharacterEditorAttachmentSlot);
	GDREGISTER_CLASS(RawAnimationComparison);
	GDREGISTER_CLASS(CharacterAdapter);
	GDREGISTER_CLASS(CharacterMappedHumanoidAdapter);
	GDREGISTER_CLASS(MixamoCharacterAdapter);
	GDREGISTER_CLASS(RetargetedMixamoAdapter);
	GDREGISTER_CLASS(PlayerBodyAdapter);
	GDREGISTER_CLASS(CharacterEditorAutorigger);
	GDREGISTER_CLASS(CharacterEditor);
	GDREGISTER_CLASS(PlantLeafShapes);
	GDREGISTER_CLASS(PlantGroundBuilders);
	GDREGISTER_CLASS(ToolAnalyzeTrace);
	GDREGISTER_CLASS(ToolAnalyzeJointTrace);
	GDREGISTER_CLASS(ToolAnalyzeV2Trace);
	GDREGISTER_CLASS(ToolParseAll);
	GDREGISTER_CLASS(GpuClothGizmoLines);
	GDREGISTER_CLASS(LabVoxelGround);
	GDREGISTER_CLASS(VoxelRealPlanet);
	GDREGISTER_CLASS(VoxelWalk);
	GDREGISTER_CLASS(CommandTool);
	GDREGISTER_CLASS(ToolMakeEnemyDefs);
	GDREGISTER_CLASS(ToolMakeWeaponStats);
	GDREGISTER_CLASS(ToolBuildBarkAtlas);
	GDREGISTER_CLASS(ToolRetargetCli);
	GDREGISTER_CLASS(ToolBuildUassetScenes);
	register_lab_classes();
	GDREGISTER_CLASS(GripAreaEditor);
	GDREGISTER_CLASS(ObjectLibrary);
	GDREGISTER_CLASS(UassetClipViewer);
	GDREGISTER_CLASS(PlanetIKSoak);
	GDREGISTER_CLASS(PlanetLab);
	GDREGISTER_CLASS(BakeJob);
	GDREGISTER_CLASS(BakeTicket);
	GDREGISTER_CLASS(ColourMatch);
	GDREGISTER_CLASS(BarkFits);
	GDREGISTER_CLASS(RockFits);
	GDREGISTER_CLASS(PlateFits);
	GDREGISTER_CLASS(LumpFits);
	GDREGISTER_CLASS(LitterFits);
	GDREGISTER_CLASS(RingFits);
	GDREGISTER_CLASS(ChipFits);
	GDREGISTER_CLASS(SoilFits);
	GDREGISTER_CLASS(WoodFits);
	GDREGISTER_CLASS(BoulderFeatures);
	GDREGISTER_CLASS(BoulderParams);
	GDREGISTER_CLASS(TileBaker);
	GDREGISTER_CLASS(BarkBaker);
	GDREGISTER_CLASS(RockBaker);
	GDREGISTER_CLASS(PlateBaker);
	GDREGISTER_CLASS(RingBaker);
	GDREGISTER_CLASS(ChipBaker);
	GDREGISTER_CLASS(SoilBaker);
	GDREGISTER_CLASS(WoodBaker);
	GDREGISTER_CLASS(LumpBaker);
	GDREGISTER_CLASS(GroundBaker);
	GDREGISTER_CLASS(PlanetBarkBake);
	GDREGISTER_CLASS(VisionDebugPanel);
	GDREGISTER_CLASS(HumanAvatar);
	GDREGISTER_CLASS(HumanAvatarHairJob);
	GDREGISTER_CLASS(RetargetSmplx);
	GDREGISTER_CLASS(SmplxJsonSource);
	GDREGISTER_CLASS(HandPresets);
	GDREGISTER_CLASS(GvhmrPack);
	GDREGISTER_CLASS(MotionMatchingController);
	GDREGISTER_CLASS(UnrealMixamoAnimation);
	GDREGISTER_CLASS(Hud);
	GDREGISTER_CLASS(ZombieAppearance);
	GDREGISTER_CLASS(EnemySpawner);
	GDREGISTER_CLASS(PlanetEnemies);
	GDREGISTER_CLASS(NPCController);
	GDREGISTER_CLASS(WorldHealthBar);
	GDREGISTER_CLASS(HumanoidActor);
	GDREGISTER_CLASS(PistolWeapon);
	GDREGISTER_CLASS(PlayerIdleVariation);
	GDREGISTER_CLASS(PlayerMMModifier);
	GDREGISTER_CLASS(PlayerMotionMatching);
	GDREGISTER_CLASS(ClimbClips);
	GDREGISTER_CLASS(FootIkRecorder);
	GDREGISTER_CLASS(PlayerLedgeHandModifier);
	GDREGISTER_CLASS(PlayerBalance);
	GDREGISTER_CLASS(ClimbRopeSwing);
	GDREGISTER_CLASS(ClimbFootSteps);
	GDREGISTER_CLASS(ClimbHandShuffle);
	GDREGISTER_CLASS(ClimbWall);
	GDREGISTER_CLASS(ClimbZipline);
	GDREGISTER_CLASS(ClimbMonkeyBars);
	GDREGISTER_CLASS(ClimbToggle);
	GDREGISTER_CLASS(PlayerClimbInstall);
	register_climb_probe_face();
	GDREGISTER_CLASS(ClimbHoldWall);
	GDREGISTER_CLASS(ClimbLadder);
	GDREGISTER_CLASS(ClimbRope);
	GDREGISTER_CLASS(PlayerClimb);
	GDREGISTER_CLASS(PlayerTempWalkNative);
	GDREGISTER_CLASS(PlayerWalkPaceNative);
	GDREGISTER_CLASS(FootIKV2StretchHoldNative);
	GDREGISTER_CLASS(FootIKV2CoreNative);
	GDREGISTER_CLASS(FootIKV2LedgeNative);
	GDREGISTER_CLASS(FootIKV2SoleNative);
	GDREGISTER_CLASS(FootIKV2Modifier);
	GDREGISTER_CLASS(FootIKV2Solver);
	GDREGISTER_CLASS(FootIKV2Debug);
}

void uninitialize_planet_crust_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		EditorPlugins::remove_by_type<McpBridgePlugin>();
		EditorPlugins::remove_by_type<GpuClothEditorPlugin>();
		return;
	}
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	ik_tune::release_state();
	HumanAvatar::clear_caches();
}

extern "C" {
GDExtensionBool GDE_EXPORT planet_crust_init(GDExtensionInterfaceGetProcAddress p_get_proc_address,
		const GDExtensionClassLibraryPtr p_library, GDExtensionInitialization *r_initialization) {
	GDExtensionBinding::InitObject init_object(p_get_proc_address, p_library, r_initialization);
	init_object.register_initializer(initialize_planet_crust_module);
	init_object.register_terminator(uninitialize_planet_crust_module);
	init_object.set_minimum_library_initialization_level(MODULE_INITIALIZATION_LEVEL_SCENE);
	return init_object.init();
}
}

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
#include "player_temp_walk_native.h"
#include "player_walk_pace_native.h"
#include "foot_ik_ledge_native.h"
#include "foot_ik_core_native.h"
#include "foot_ik_modifier_native.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/defs.hpp>
#include <godot_cpp/godot.hpp>

using namespace godot;

void initialize_planet_crust_module(ModuleInitializationLevel p_level) {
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
	GDREGISTER_CLASS(FootIKV2LockNative);
	GDREGISTER_CLASS(FootIKV2BodySmootherNative);
	GDREGISTER_CLASS(FootIKV2GroundFilterNative);
	GDREGISTER_CLASS(FootIKV2KneeHintNative);
	GDREGISTER_CLASS(PlayerStairControllerNative);
	GDREGISTER_CLASS(PlayerBodyPoseMathNative);
	GDREGISTER_CLASS(PlayerLocomotionTransitionNative);
	GDREGISTER_CLASS(PlayerStairClipsNative);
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
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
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

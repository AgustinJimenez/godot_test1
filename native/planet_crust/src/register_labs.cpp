// The labs and checks of tests/manual. They are runtime classes: opening one of their scenes in the editor shows it and does not run it (a check ends by
// quitting, which would close the editor). A class whose parent is one of our plain classes (CommandTool, WorldSwim) must be a plain class too: the engine
// refuses a runtime child of one. CommandTool does nothing in the editor by itself.

#include "register_labs.h"

#include "check_enemies_native.h"
#include "check_humans_native.h"
#include "check_planet_native.h"
#include "check_player_native.h"
#include "check_world_native.h"
#include "lab_als_native.h"
#include "lab_anim_joint_native.h"
#include "lab_climb_course_native.h"
#include "lab_climb_native.h"
#include "lab_clip_checks_native.h"
#include "lab_cloth_native.h"
#include "lab_dg_stage_native.h"
#include "lab_foot_ik_native.h"
#include "lab_ground_native.h"
#include "lab_gvhmr_native.h"
#include "lab_hand_grab_native.h"
#include "lab_human_rig_native.h"
#include "lab_item_native.h"
#include "lab_joint_recorder_native.h"
#include "lab_ledge_anim_native.h"
#include "lab_locomotion_native.h"
#include "lab_motion_matching_native.h"
#include "lab_plants_native.h"
#include "lab_ragdoll_native.h"
#include "lab_rooms_native.h"
#include "lab_square_compare_native.h"
#include "lab_moves_native.h"
#include "lab_walk_native.h"
#include "lab_weapons_native.h"
#include "lab_world_native.h"

using namespace godot;

void register_lab_classes() {
	GDREGISTER_CLASS(LabWaker);
	GDREGISTER_RUNTIME_CLASS(LabCheck);
	GDREGISTER_RUNTIME_CLASS(EnemyNoiseListener);
	GDREGISTER_RUNTIME_CLASS(EnemyDamageCheck);
	GDREGISTER_RUNTIME_CLASS(EnemyAICheck);
	GDREGISTER_RUNTIME_CLASS(EnemyArenaCheck);
	GDREGISTER_RUNTIME_CLASS(EnemyArenaSmoke);
	GDREGISTER_RUNTIME_CLASS(EnemyDefsCheck);
	GDREGISTER_RUNTIME_CLASS(EnemyProbe);
	GDREGISTER_RUNTIME_CLASS(EnemyZombieBuildCheck);
	GDREGISTER_RUNTIME_CLASS(EnemyLab);
	GDREGISTER_RUNTIME_CLASS(LabFootIkEdgeTurn);
	GDREGISTER_RUNTIME_CLASS(LabFootIkPerfProbe);
	GDREGISTER_RUNTIME_CLASS(LabFootIkSession);
	GDREGISTER_RUNTIME_CLASS(LabFootIkViewer);
	GDREGISTER_RUNTIME_CLASS(LabFootIkRow);
	GDREGISTER_RUNTIME_CLASS(LabFootIkLedges);
	GDREGISTER_RUNTIME_CLASS(LabFootIkCapture);
	GDREGISTER_RUNTIME_CLASS(LabFootIkSlopeSweep);
	GDREGISTER_RUNTIME_CLASS(LabJointRecorder);
	GDREGISTER_CLASS(ClimbPlaygroundPool);
	GDREGISTER_RUNTIME_CLASS(ClimbCourse);
	GDREGISTER_RUNTIME_CLASS(LabClimb);
	GDREGISTER_RUNTIME_CLASS(ClimbWallRunLab);
	GDREGISTER_RUNTIME_CLASS(ClimbWallLab);
	GDREGISTER_RUNTIME_CLASS(ClimbBalanceLab);
	GDREGISTER_RUNTIME_CLASS(ClimbCornerLab);
	GDREGISTER_RUNTIME_CLASS(ClimbVaultLab);
	GDREGISTER_RUNTIME_CLASS(ClimbClipInfo);
	GDREGISTER_RUNTIME_CLASS(ClimbLedgeLab);
	GDREGISTER_RUNTIME_CLASS(ClimbTallWallLab);
	GDREGISTER_RUNTIME_CLASS(LedgeAnimLab);
	GDREGISTER_RUNTIME_CLASS(LedgePlayerLab);
	GDREGISTER_RUNTIME_CLASS(PlayerEyeCheck);
	GDREGISTER_RUNTIME_CLASS(PlayerTorchArmCheck);
	GDREGISTER_RUNTIME_CLASS(PlayerPoseProbe);
	GDREGISTER_RUNTIME_CLASS(FootIkSolverCheck);
	GDREGISTER_RUNTIME_CLASS(FootIkNativeCheck);
	GDREGISTER_RUNTIME_CLASS(LeafLab);
	GDREGISTER_RUNTIME_CLASS(PlantLab);
	GDREGISTER_RUNTIME_CLASS(SquareCompareViewer);
	GDREGISTER_RUNTIME_CLASS(TreeBuilderLab);
	GDREGISTER_RUNTIME_CLASS(WorldLab);
	GDREGISTER_RUNTIME_CLASS(WorldBarkBakeCapture);
	GDREGISTER_RUNTIME_CLASS(WorldBarkViewer);
	GDREGISTER_CLASS(WorldBranchCheck);
	GDREGISTER_RUNTIME_CLASS(WorldCabinViewer);
	GDREGISTER_RUNTIME_CLASS(WorldIKCheck);
	GDREGISTER_RUNTIME_CLASS(WorldLeafViewer);
	GDREGISTER_RUNTIME_CLASS(WorldLitterBakeCapture);
	GDREGISTER_RUNTIME_CLASS(WorldLumpBakeCapture);
	GDREGISTER_CLASS(WorldPlantBench);
	GDREGISTER_RUNTIME_CLASS(WorldRenderStats);
	GDREGISTER_RUNTIME_CLASS(WorldRockBakeCapture);
	GDREGISTER_RUNTIME_CLASS(WorldRockLab);
	GDREGISTER_RUNTIME_CLASS(WorldRockViewer);
	GDREGISTER_CLASS(WorldSpeciesCheck);
	GDREGISTER_RUNTIME_CLASS(WorldSpeciesViewer);
	GDREGISTER_RUNTIME_CLASS(WorldSteepCheck);
	GDREGISTER_RUNTIME_CLASS(WorldSurfaceCheck);
	GDREGISTER_RUNTIME_CLASS(WorldSwapCheck);
	GDREGISTER_RUNTIME_CLASS(WorldWaterWalkCheck);
	GDREGISTER_RUNTIME_CLASS(WorldWoodBakeCapture);
	GDREGISTER_CLASS(CheckPlanetChartTimes);
	GDREGISTER_CLASS(CheckPlanetCloudGpu);
	GDREGISTER_CLASS(CheckPlanetForestDensity);
	GDREGISTER_CLASS(CheckPlanetGeneration);
	GDREGISTER_CLASS(CheckPlanetHeightJumps);
	GDREGISTER_CLASS(CheckPlanetNoiseGolden);
	GDREGISTER_CLASS(CheckPlanetSteepWalls);
	GDREGISTER_CLASS(CheckPlanetStoniness);
	GDREGISTER_CLASS(CheckPlanetUndergrowth);
	GDREGISTER_CLASS(CheckPlanetWaterMesh);
	GDREGISTER_RUNTIME_CLASS(PlanetSwayLab);
	GDREGISTER_RUNTIME_CLASS(CharacterStoreCheck);
	GDREGISTER_RUNTIME_CLASS(HairStyleStoreCheck);
	GDREGISTER_RUNTIME_CLASS(HumanAvatarCheck);
	GDREGISTER_RUNTIME_CLASS(HumanEyesCheck);
	GDREGISTER_RUNTIME_CLASS(HumanBodyHairCheck);
	GDREGISTER_RUNTIME_CLASS(HumanClothNativeCheck);
	GDREGISTER_RUNTIME_CLASS(HumanSwayCheck);
	GDREGISTER_RUNTIME_CLASS(HumanRigCheck);
	GDREGISTER_RUNTIME_CLASS(HumanBrowsCheck);
	GDREGISTER_RUNTIME_CLASS(HumanHairCheck);
	GDREGISTER_RUNTIME_CLASS(ClothNormalsCheck);
	GDREGISTER_RUNTIME_CLASS(ClothBufferCheck);
	GDREGISTER_RUNTIME_CLASS(ClothSleeveMotionCheck);
	GDREGISTER_RUNTIME_CLASS(ClothSleeveProbe);
	GDREGISTER_RUNTIME_CLASS(HumanClothCheck);
	GDREGISTER_RUNTIME_CLASS(HumanRigLab);
	GDREGISTER_RUNTIME_CLASS(HumanAvatarProfile);
	GDREGISTER_RUNTIME_CLASS(HumanAvatarShot);
	GDREGISTER_RUNTIME_CLASS(LocomotionDirectionLab);
	GDREGISTER_RUNTIME_CLASS(LocomotionSnapLab);
	GDREGISTER_RUNTIME_CLASS(WeaponsCheck);
	GDREGISTER_RUNTIME_CLASS(WeaponsGripLab);
	GDREGISTER_RUNTIME_CLASS(WeaponsLook);
	GDREGISTER_RUNTIME_CLASS(RagdollCheck);
	GDREGISTER_RUNTIME_CLASS(RagdollLimpCheck);
	GDREGISTER_RUNTIME_CLASS(RagdollLab);
	GDREGISTER_RUNTIME_CLASS(RagdollRehitCheck);
	GDREGISTER_RUNTIME_CLASS(RagdollStaggerCheck);
	GDREGISTER_RUNTIME_CLASS(RagdollProbe);
	GDREGISTER_RUNTIME_CLASS(RagdollJointProbe);
	GDREGISTER_RUNTIME_CLASS(ClothBenchLab);
	GDREGISTER_RUNTIME_CLASS(OutfitClothLab);
	GDREGISTER_RUNTIME_CLASS(OutfitCoverageViewer);
	GDREGISTER_RUNTIME_CLASS(ItemPropsViewer);
	GDREGISTER_RUNTIME_CLASS(ItemLab);
	GDREGISTER_RUNTIME_CLASS(HandGrabLab);
	GDREGISTER_RUNTIME_CLASS(GroundLab);
	GDREGISTER_RUNTIME_CLASS(RoomGenerationViewer);
	GDREGISTER_RUNTIME_CLASS(DGLocomotionBody);
	GDREGISTER_RUNTIME_CLASS(DGLocomotionVisual);
	GDREGISTER_RUNTIME_CLASS(DGYBotVisual);
	GDREGISTER_RUNTIME_CLASS(DGPlayerVisual);
	GDREGISTER_RUNTIME_CLASS(DGLocomotionLab);
	GDREGISTER_RUNTIME_CLASS(DGPlayerViewer);
	GDREGISTER_RUNTIME_CLASS(DGLocomotionCheck);
	GDREGISTER_CLASS(AlsBodyFacade); // (a child of PlayerBody, which is no runtime class)
	GDREGISTER_RUNTIME_CLASS(AlsSpineTwist);
	GDREGISTER_RUNTIME_CLASS(AlsMantleHands);
	GDREGISTER_RUNTIME_CLASS(AlsLocomotionPrototype);
	GDREGISTER_RUNTIME_CLASS(WalkLabModifier);
	GDREGISTER_RUNTIME_CLASS(WalkStepMarks);
	GDREGISTER_RUNTIME_CLASS(WalkLab);
	GDREGISTER_RUNTIME_CLASS(MoveModifier);
	GDREGISTER_RUNTIME_CLASS(MovesLab);
	GDREGISTER_RUNTIME_CLASS(AlsLocomotionCheck);
	GDREGISTER_RUNTIME_CLASS(AnimJointCheck);
	GDREGISTER_RUNTIME_CLASS(ClipHeadSway);
	GDREGISTER_RUNTIME_CLASS(ClipArmSwing);
	GDREGISTER_RUNTIME_CLASS(ClipShoulderLook);
	GDREGISTER_RUNTIME_CLASS(ClipWalkLayer);
	GDREGISTER_RUNTIME_CLASS(ClipGaitDrift);
	GDREGISTER_RUNTIME_CLASS(ClipRawSkeleton);
	GDREGISTER_RUNTIME_CLASS(ClipHandOrient);
	GDREGISTER_RUNTIME_CLASS(ClipHandIk);
	GDREGISTER_RUNTIME_CLASS(ClipBodyStub);
	GDREGISTER_RUNTIME_CLASS(ClipVariationPanel);
	GDREGISTER_RUNTIME_CLASS(ClipGaitPanel);
	GDREGISTER_RUNTIME_CLASS(ClipTweaksPanel);
	GDREGISTER_RUNTIME_CLASS(ClipViewer);
	GDREGISTER_RUNTIME_CLASS(ClipWalkCheck);
	GDREGISTER_RUNTIME_CLASS(ClipKneeCheck);
	GDREGISTER_RUNTIME_CLASS(ClipArmsCheck);
	GDREGISTER_RUNTIME_CLASS(ClipWalkCapture);
	GDREGISTER_RUNTIME_CLASS(ClipPoseTrace);
	GDREGISTER_RUNTIME_CLASS(ClipIdleCheck);
	GDREGISTER_RUNTIME_CLASS(GvhmrDebug);
	GDREGISTER_RUNTIME_CLASS(GvhmrViewer);
	GDREGISTER_RUNTIME_CLASS(GvhmrFeet);
	GDREGISTER_RUNTIME_CLASS(GvhmrEditorCheck);
	GDREGISTER_RUNTIME_CLASS(GvhmrLibraryCheck);
	GDREGISTER_RUNTIME_CLASS(GvhmrRetarget);
	GDREGISTER_RUNTIME_CLASS(AlsRetargetViewer);
	GDREGISTER_RUNTIME_CLASS(AnimationViewer);
	GDREGISTER_RUNTIME_CLASS(MotionMatchPlay);
	GDREGISTER_RUNTIME_CLASS(PoseSearchLab);
}

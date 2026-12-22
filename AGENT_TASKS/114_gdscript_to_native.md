# 114 - GDScript to native C++: what is left

Goal (user): convert the project's GDScript to native C++ (planet_crust GDExtension), block by block, each one compared old against new before the
script is deleted. Commit and push only when the user asks.

## Done

- [x] Player, player body, climbing, foot IK, humanoid retargeting, items, enemies, HUD and UI, graphics settings, flat world, bakers (commit `4b5d4ff5`).
- [x] Character creator and outfit fit editor (`e116f14d`).
- [x] Human body lab / character editor: `HumanBodyLab` (`f26734ed`).
- [x] Planet lab, its checks, forest walk and foot IK soak: `PlanetLab`, `PlanetIKSoak` (`f26734ed`).
- [x] GPU cloth solver (`GPUClothSolver`, `GPUClothCollider`, the pose tap; `native/planet_crust/src/gpu_cloth_*.cpp`). Not committed yet.
  - Particle positions are bit for bit the script's in every recorded set-up (flat sheets with pins, fishing line, edge, self and moving colliders;
    the body lab's clothes; body-derived sphere and voxel colliders), within what two runs of the script already differed.
  - `humans_check.sh --render` passes. `cloth_check.sh` gives the same figures as before: it was already red (leak messages at exit count as
    failures, and the male sleeve motion has 11 contacts inside).
  - Not verified by eye: the editor gizmos (they parse), the debug overlay, `cloth_lab` in a window (it loads).

## Next (asked for, in this order)

- [ ] **Tools** (`tools/`):
  - [x] One-shot tools, now native nodes run by a scene (`tool_data_native.cpp`, `tool_assets_native.cpp`): enemy definitions, weapon stats, bark atlas,
    retargeting CLI, Unreal clip scenes, grip area editor. Outputs identical to the scripts' (23 files). Not committed.
  - [x] Object library and Unreal clip viewer (`tool_viewers_native.cpp`): same controls and pictures. Not committed.
  - [x] The unused foot IK helpers (`tools/foot_ik`) and the body region mask (`foot_tools_native.cpp`): 3,934 old-against-new checks, 0 differences. Not committed.
  - [x] Character editor (`tools/character_editor`, all of it): native `CharacterEditor` in `character_editor_*_native.cpp`, plus the
    adapters, leaves and autorigger. Only the scene and the reference images are left there. Not committed.
    Compared old against new with two black-box probes (251 and 95 steps: UI, mouse, MCP bridge, library, packages, rig, custom rig):
    identical, except the size label of one generated scene (0.01 KiB) and the pose cards (the old editor read a preset before closing
    it, so a just-saved pose showed "Unknown object"; fixed). Thumbnails and screen capture checked in a window.
    Not exercised: the import dialogs (they need the running editor).
- Fixed on the way: `HumanAvatarHairJob` was freed while its worker thread still grew the hair (crash when switching characters
  quickly). It now waits for the task before being deleted.
- [x] **Voxel lab** (`tests/manual/voxel`): `LabVoxelGround`, `VoxelRealPlanet`, `VoxelWalk`. Not committed. Compared on the double engine, windowed.
  `real_planet_generator.gd` stays: it extends the engine module class `VoxelGeneratorScript`, which a GDExtension cannot subclass
  (the module's C++ `VoxelGeneratorPlanet` is what the lab uses). Not checked: G/H/F5 keys, `--voxel-save`, the colour window by eye.
  The game can hang on quit after a `--voxel` check (seen with the old script too).

## Not asked for yet

- Tests and labs under `tests/` (~40,000 lines). Porting a check to the language of the code it checks is of doubtful value: ask first.
- `scripts/analyze_*.gd`, `scripts/parse_all.gd` (~1,300 lines, trace analysis).
- `systems/world_gen/flora/plant_leaf_shapes.gd`, `plant_ground_builders.gd` (~360 lines, used by test labs only).
- `addons/mcp_bridge` (~550 lines, editor bridge).

## Not to be ported

- Third-party addons: `godot_ai` (~59,000 lines, editor plugin), `sky_3d` (~2,500 lines).
- The user's untracked work in progress (animation and climbing tools and labs).

## Notes

- Keep native source files under 1000 lines (`scripts/check.sh`).
- godot-cpp empties a `String` / `Array` / `Dictionary` assigned to itself: do not pass a member by reference to a method that assigns it.
- Two runs of the same script can differ (threads, wall clock): measure that before calling a difference a port bug.

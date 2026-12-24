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
  `real_planet_generator.gd` stayed then: it extends the engine module class `VoxelGeneratorScript`, which a GDExtension cannot subclass
  (the module's C++ `VoxelGeneratorPlanet` is what the lab uses). Not checked: G/H/F5 keys, `--voxel-save`, the colour window by eye.
  The game can hang on quit after a `--voxel` check (seen with the old script too).

## The rest (asked for afterwards; tests left out)

- [x] Plant leaf shapes and mushroom clumps (`plant_flora_tools_native.cpp`): 1,476 old-against-new checks, 0 differences.
- [x] Trace analysers and `parse_all` (`tool_trace*_native.cpp`, run as `scripts/<name>.tscn`): 14 runs on real traces, identical output.
- [x] GPU cloth gizmos (`editor_cloth_gizmo_native.cpp`): 46 line-geometry checks, 0 differences. Not looked at in the editor viewport.
- [x] MCP editor bridge (`editor_mcp_bridge_native.cpp`): 51 of 52 replies identical to the script bridge in a temporary headless editor
  (only the `reload_bridge` text differs). No live reload any more. `project.godot` no longer lists `mcp_bridge` (that one line).
- [x] `tests/`: first left in GDScript by the user's choice; ported on 2026-12-24 when the user asked for all of it. Every scene keeps its path, a former `-s script.gd` is now
  the scene of the same name (older task files still say `.gd`). Code: `lab_*_native`, `check_*_native`, base classes `LabCheck` and the coroutine helper `lab_script.h` (C++20),
  registered in `register_labs.cpp`. Each group was run old against new. Not committed. Earlier pieces:
  - [x] `general_playground.gd` trace recorder, foot markers and their measurements (`lab_foot_probe*.cpp`): 990 trace rows identical to the script
    (one field 9 nm apart); 15 -> 59.6 fps under Play with the saved character (its sole has ~9000 vertices, the default one ~400).
  - [x] Rest of the general playground: the lab itself (`lab_gp_*.cpp`), the climb section, the tuning panel (`lab_ik_tune_*.cpp`) and the
    stations (`lab_station_*.cpp`); the eight scripts are deleted. Compared with the scripts: the walk check and a sideways-walk check print
    identical logs, the foot IK suite gives the same PASS/FAIL lines and figures (ragdoll and station lines differ from the ragdoll fix),
    the panel's four headless tests match.
- [x] `real_planet_generator.gd`: deleted. Its C++ twin is the engine module's `VoxelGeneratorPlanet`, now the only generator (`--voxel-gdscript` and `--gdscript-gen` are gone; the walk test
  gave the same result with both).

- [x] Sky3D (`addons/sky_3d/src`, 7 scripts, 2,548 lines; the procedural world's default sky): now `sky3d_*.cpp` with the same class, property and signal
  names (`Sky3D`, `SkyDome`, `TimeOfDay`). The addon folder keeps the shaders, textures and license; `plugin.cfg` is gone (native classes need no plugin).
  Checked against the scripts with a 76,669-line dump (all properties, shader parameters, lights and signals over dates, places and hours) on both engines:
  equal to rounding; pictures at 6 hours x 3 directions differ by 0.5/255 or less on average. One intended difference: `wind_direction` keeps the angle that was
  set even when it is a full turn away from -180..180 (the script's comparison flipped with rounding). Updates of the add-on now have to be ported by hand.

## Not to be ported

- `addons/godot_ai` (161 files, a third-party editor plugin that updates itself): the user decided on 2026-12-24 to leave it alone for now. A started port is parked,
  unused and untested, in `native/godot_ai` (its README has the state) and `tools/gd_to_cpp`.
- (The user's untracked animation scripts were ported too; the originals are in `../godot_test1_old_gdscript`.)

## Notes

- Keep native source files under 1000 lines (`scripts/check.sh`).
- godot-cpp empties a `String` / `Array` / `Dictionary` assigned to itself: do not pass a member by reference to a method that assigns it.
- Two runs of the same script can differ (threads, wall clock): measure that before calling a difference a port bug.

# 092 Planet scene GDScript -> C++ (GDExtension in native/planet_crust)

Request: turn every GDScript file that makes the planet scene work (systems/planet/*.gd, ~11.4k lines) into C++.
User is AFK; a 4-minute wakeup loop reminds the agent to continue. No questions: decide, record here.

## Rules
- One file (or tight group) per step. Port keeps the class_name, method names, signals, exported properties, so scenes and callers do not change.
- Native class replaces the .gd (git rm the .gd, keep .tscn references valid; update scripts/uids).
- Verify each step: build (scripts/build_native.sh), planet lab headless checks, a screenshot where visual.
- Commit with explicit paths only. Never touch the user's uncommitted files (addons/godot_ai, project.godot, tools/bark/fits).
- Don't rebuild while the DLL is locked; if locked, work on the next port's source and retry.
- Order: hot paths first, then world/glue, UI last.

## Order / status
(see log below; mark [x] when committed)

## Log
- [x] planet_settings (Resource, exports as NP_FIELD/NP_BIND). Check: `LOG_DIR=/e/Temp/pc092 bash scripts/planet_check.sh --quick` (needs PATH=/e/Temp/bin; baseline: all PASS except lint = gdlint not installed).
- Plan, leaf-first: clock, tectonics, star/star_light/star_system, air, sun_glow, dust, frame, rock(twin), moon, tides, climate, seasons, noise, drainage*, chart*, ... then tile/surface/scatter/turf/sway, world, map, UI last.
- [x] planet_clock (helpers: /e/Temp/reg.sh Class header, /e/Temp/pc.sh runs checks; write files with Write tool, heredocs fail)
- [x] planet_tectonics (ctor args -> PlanetTectonics.create(seed, plates); float consts -> get_continent() etc.; no ctor args on native classes: use static create)
- [x] star, star_light, star_system (typed arrays: TypedArray<> + PROPERTY_HINT_ARRAY_TYPE so GDScript infers Array[Star])
- [x] planet_moon, planet_tides, planet_air (static math; vector consts -> static fns)
- [x] planet_frame (tile arg typed Object* until PlanetTile is native)
- [x] planet_rock (native enums have no .size(): kind_count()). Stray console godot holds the DLL: /e/Temp/b.sh kills them then builds
- [x] planet_seasons, planet_climate (script fallbacks dropped; generation_native_check lost its script reference comparisons). helper: /e/Temp/commit.sh msg paths...
- [x] planet_seasons, planet_climate (script fallbacks dropped). helper: /e/Temp/commit.sh msg paths...
- [x] planet_drainage, planet_drainage_cache (cache key now hashes native-class storage props + dll mtime)
- [x] planet_weather (holds noise by ObjectID, no ref cycle)
- [x] planet_noise (create(settings); script reference removed, --native-check deleted; tests/manual/planet/noise_golden_check.tscn = golden hash check in planet_check.sh; macro_height is now the native one incl. erosion). GDScript deps reached by script load for now: species_registry, planet_scatter.species_table, flora_meshes.VARIANTS
- [x] planet_crust_guard, undergrowth, shells, dust, motes, sway_tree (nodes of the scene held by id: NP_OBJECT/NP_BIND_OBJECT). NOT portable as-is: planet_swim, planet_fauna (extend GDScript WorldSwim/WorldFauna), planet_imprinter (await). Motes/dust/shells have no automated check: look at them in the final visual pass.
- [x] planet_sway
- [x] planet_map_log, planet_chart_profile, planet_ground_bake (ground bake only checked by loading: LOOK at the ground in the visual pass)
- [x] planet_cloud_gpu, planet_sun_glow. WARNING: never declare file-scope statics of engine types (Array, RID, PackedXArray...): the DLL fails to load (Error 1114); use a lazily allocated struct. Visual check at the lab (--grounded --plants shot) is fine; the sun glow itself not yet looked at
- [x] planet_turf (FloraMeshes reached through its script: flora_script()->call). Remaining that CANNOT be native while their GDScript base exists: planet_atmosphere (WorldAtmosphere), planet_swim (WorldSwim), planet_fauna (WorldFauna)
- [x] planet_scatter (statics via set_trees_on(); Script::get("detailed") reads FloraMeshes static var fine; lab screenshot shows trees/grass OK). Next: planet_tile, planet_surface, planet_chart, planet_world, map/UI, footprints, recorder, impostors/imprinter/dents (await -> signals)
- [x] planet_tile (MeshBuilder reached via script new(): keep it in a Ref<RefCounted>, never a raw Object* from a temporary Variant). User asked: run my visual tests in the BACKGROUND on screen 1 (--screen 1 --windowed, run_in_background)
- [x] planet_surface. QUEUED after the port (user request): IK on the planet: load the planet scene, walk a long while, read the Foot IK v2 logs, find what is off, fix the bug; many runs, same 4-minute loop. Write it up in AGENT_TASKS/093_foot_ik_planet_soak.md
- [x] planet_chart (NAMES -> names(); a native Object* property is untyped for GDScript: cast with 'as Node3D' in scripts)
- [x] planet_world (GDScript-extending nodes are made through their scripts and held by id; scripts that infer types from planet.atmosphere etc. need explicit types: find them with a load-all script /e/Temp/loadall.gd and the planet checks). Not yet re-seen on screen: vis_after_4.png
- [x] planet_recorder. PlanetWorld::make_scripted now fails loudly instead of crashing on a script that does not load
- [x] planet_dents, planet_imprinter, planet_footprints (await -> RenderingServer frame_post_draw one-shot + a Callable). Desert walk run in background (vis5.summary) to see dents/dust errors
- [x] planet_impostors, planet_cloud_shell. (windowed checks of impostors/cloud shell/dents: see the visual pass)
- [x] universe_save, universe_settings, planet_map_labels. Remaining: planet_map (994), map_tiles, map_cache, map_globe, map_overlay, map_time_bar, planet_menu, universe_start_menu; cannot be native: planet_atmosphere/swim/fauna
- [x] planet_map_cache/tiles/overlay/time_bar (the map UI itself still script: look at it with --show-map)
- [x] planet_map_globe. NOTE: the second monitor is not connected right now (Godot says screen_count = 1): windows open on the main screen. Map (atlas) checked on screen: works. Remaining: planet_map (994), planet_menu (275), universe_start_menu (160)
- [x] planet_menu, universe_start_menu. Remaining: planet_map (994) + the three that cannot be native
- [x] planet_map (native/planet_crust/src/planet_map_ui_native.*; planet_map_native.* is the older PlanetMapNative, do not overwrite it). Needs the windowed --map-check and --show-map looks

## Result (end of the port session)
Native now (all in native/planet_crust/src, the .gd files are removed): PlanetSettings, PlanetClock, PlanetTectonics, Star/StarLight/StarSystem,
PlanetMoon/Tides/Air, PlanetFrame, PlanetRock, PlanetSeasons/Climate, PlanetDrainage(+Cache), PlanetWeather, PlanetNoise, PlanetCrustGuard,
Undergrowth, Shells, Dust, Motes, SwayTree, Sway, MapLog, ChartProfile, GroundBake, CloudGpu, SunGlow, Turf, Scatter, Tile, Surface, Chart, World,
Recorder, Dents, Imprinter, Footprints, Impostors, CloudShell, UniverseSave/Settings, MapLabels, MapCache/Tiles/Overlay/TimeBar, MapGlobe, Menu,
UniverseStartMenu, Map.
Still GDScript in systems/planet: planet_atmosphere.gd (extends WorldAtmosphere, which pulls the Sky3D add-on), planet_swim.gd (extends WorldSwim),
planet_fauna.gd (extends WorldFauna): a native class cannot extend a script; they move only if their flat-world bases are ported too.
Plus planet_bark_bake.gd (the baking coroutines moved out of PlanetWorld: they wait for frames).
Checks: scripts/planet_check.sh (all PASS but lint: gdlint is not installed), noise_golden_check hash, windowed lab shots (forest, impostors from the
air, the map, the start menu), --map-check.
Not compared against the old GDScript behaviour (no reference left): ground bake, sun glow, motes/dust/dents, impostor swap timing.
- [x] planet_atmosphere (native class, no WorldAtmosphere base; world_weather.gd's atmosphere untyped), planet_fauna (native; deer/rabbit meshes via mesh_builder.gd). planet_swim stays script (Player properties each physics frame).

Autonomous round (2026-11-16, uncommitted): `PlayerStairClipsNative` (native/planet_crust/src/player_stair_clips_native.cpp) holds the logic of `actors/player/player_stair_clips.gd` (the staircase ray, `select_walk`, `walk_rate`, `clamp_rate`, `is_stair_target`); the GDScript class keeps its names and the clip retargeting (it needs GDScript-only classes). The noise golden hash was already stale before the rock work (it failed with 24c0423b...); refreshed to f7075fbf... after the 15-rock change (planet numbers changed on purpose). Planet-check failures (sway, turf, guard, and probably planet/walk) came from the TEMPORARY planet_lab defaults (trees off, fixed spawn): check runs (`--...-check`) now use the real defaults, sway/turf/guard PASS. gdlint is not on PATH for `planet_check.sh` (it passes under scripts/check.sh).
Result of that round: planet, save and walk checks PASS with the real defaults (planet `steps=40 walked=2372 m off_floor=40`, walk `travelled=429 m on_floor=99%`), sway/turf/guard PASS, noise golden PASS (refreshed), world checks and species/branches/undergrowth PASS; `planet_check.sh` fails only its lint line (no `gdlint` on PATH here; `scripts/check.sh` runs it and passes). New flora: 7 trees + 6 low plants (041), 6 crust rocks (041). The foot IK suite: 59 PASS (with the landing check). All uncommitted and unjudged by eye.
`PlayerLocomotionTransitionNative` (player_locomotion_transition_native.cpp) replaces `actors/player/player_locomotion_transition.gd` (deleted; `player_body.gd` calls it): the phase-matched crossfade between clips of one gait group.
`PlayerBodyPoseMathNative` (player_body_pose_math_native.cpp) replaces `actors/player/player_body_pose_math.gd` (deleted): `manual_global_pose`, `swing_between`, `bake_held_track`, the three functions the clip baking in `player_body.gd` calls per bone per sample at load; the script's FABRIK solver, key setter and two skeleton measures had no callers and are gone. Lab numbers unchanged (ramp45 foot step 0.117, ankle error 0.0023).
Planet checks (2026-11-16, after the 20-rock change): `scripts/planet_check.sh --quick` 21/21 PASS (lint now uses the project's `.venv/bin/gdlint` like `scripts/check.sh`); foot IK suite 59 PASS. Nothing in this round is committed or has been judged by eye: the new trees/plants/rocks and the stair pace need a look in the game.

## player_temp_walk.gd to native (which walk is the real one)

The walk the player actually plays, from the constants: `ENABLED`, `CHOICE = 4` (the Action Pack's Mixamo `walking.fbx` at 0.575 playback) as `unarmed_walk`; A / D alone play the ALS `N_Walk_LF` / `N_Walk_RF` (`SIDE_SET = 3`, yaw 0); `BACK_BODY_TURN` (S+A / S+D turn the body 45 degrees and play the walk in reverse). Headless keeps the UAL walk unless `PlayerTempWalk.use_in_headless` (the lab's `--temp-walk`). Everything else (UAL1/UAL2 walks, Human Basic Motions, GALS, ALS diagonals/backward, Action Pack strafes, `SIDE_BODY_TURN`, the directional set) was switched off by a constant: dead code, removed (git history keeps it).

`PlayerTempWalkNative` (new): the state (`clip_speed`, forward and side clip lengths), `ref_speed`, `sprint_ref`, `turns_body`, `back_diagonal`, `body_turn`, `in_place`, `yawed`. `player_temp_walk.gd` keeps only the loading (`apply`, `apply_side`, `_mixamo`, `_als`): it needs `HumanoidRetargeter` and the action-pack helper, which are GDScript (825 + 170 lines; the next conversion if the retargeting should be native too). Callers now use the native class (player.gd, player_body.gd, player_stair_clips.gd, the directional library). `player_body.gd` itself stays script: it is the scene glue (exports, character swap, flashlight, signals) around the retarget code. Suite 59 PASS, `scripts/check.sh` passes; the look of the window walk is unjudged.

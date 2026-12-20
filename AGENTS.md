# AGENTS.md

Repository guidance for coding agents. Keep this file short and durable: do not append session
history, live coordinates, rejected experiments, or long feature specifications here. Put active
evidence in the relevant `AGENT_TASKS/NNN_name.md` file; Git preserves old revisions.

## Project and task workflow

This is a first-person experiment and learning sandbox (not a survival-horror game, despite the
project name) built with Godot 4.8 (Forward+, Jolt) and statically typed GDScript. Explain Godot ideas briefly in plain language when building systems.

The user is not a game or IK developer and judges Foot IK work only by whether the animation looks
smooth. For Foot IK discussion, lead with outcomes (smooth or not, fast or not, buggy or not) and
keep architecture/terminology out unless explicitly asked; save the technical detail for
`AGENT_TASKS/` files. A live-test verdict on a Foot IK fix only needs about 2-3 idle animation
loops, not an extended soak.

Active work lives directly in the `AGENT_TASKS/` folder, one independent `NNN_name.md` file per
task - there is no separate pointer file selecting a "current" one. Completed or parked work
remains in its own numbered file. Update `AGENTS.md` only for rules likely to prevent
rediscovery across several future tasks. There is no centralized planning document; numbered
tasks and the code/tests describe the current state.
Keep the active task a concise current handoff: replace superseded status instead of appending
session history, and move long investigation narratives to `AGENT_TASKS/archive/`.

Before editing, inspect the working tree. Existing changes belong to the user; preserve unrelated
work. Do not commit gameplay, animation, or visual changes until the user has tested them live and
explicitly confirmed the result.

**Same bug class three times = rethink, do not patch again.** When live logs show the same kind of
failure (foot flips, pelvis ratchet, snap on a mode switch) after two or more targeted fixes, or a fix
turns an unrelated regression check red, stop adding rules. Name the shared cause (usually one decision
made from one sample, redone every frame), write a short design note in `AGENT_TASKS/` (see `037`),
agree it with the user, then change the decision itself in small stages, each gated on the suite. Delete
the guards the new design makes redundant instead of keeping them.

Authenticate GitHub pushes for this repository as `AgustinJimenez`. Keep that selection
repository-local; do not change the globally active GitHub CLI account to make a push.

## Commands and validation

The `godot` command is the installed Godot 4.7 mono build.

```sh
python3 -m venv .venv
.venv/bin/pip install -r requirements-dev.txt
scripts/check.sh
.venv/bin/pre-commit install
godot --headless --import
godot --headless --quit-after 10
godot --path . res://levels/<scene>.tscn
godot --doctool <path> --headless
```

`scripts/check.sh` is the canonical project-wide lint, import, and GDScript parse check used by the
pre-commit hook and CI. Keep `.gdlintrc`'s 1000-line ceiling and disabled
`class-definitions-order` unless deliberately changing the convention.

### Native planet crust (C++), once per machine

`native/planet_crust` is an optional GDExtension (the ground height, the rock colours, a tile's mesh, the
drainage and the river valleys of a planet in C++). The GDScript (`PlanetTectonics`, `PlanetNoise`,
`PlanetRock`, `PlanetTile`) stays the reference and the fallback, but without the library a planet is
about 5 times slower to build and has no river valleys, and the game prints one line saying so.

- **First thing on a new machine or clone** (Windows in Git Bash, a Mac in Terminal): `scripts/setup_native.sh`.
  It fetches godot-cpp and scons into `~/.cache/godot-native`, builds the library, and adds a line to the
  clone's post-merge and post-checkout hooks so that a pull or a checkout rebuilds it when the C++ changed
  (log: `native/planet_crust/build.log`). Needs git, python3 and a C++ compiler (Xcode command line tools on a
  Mac, MinGW on Windows). `scripts/build_native.sh [--force] [--release] [--double]` builds alone and does
  nothing when the library is up to date. The built libraries are not committed.
- **The user is on the Windows PC, sometimes by remote control from a Mac** (the game runs on the PC: the
  Windows libraries in `native/planet_crust/bin` are the ones that matter), and has a clone on a Mac too (the
  macOS build is written but not yet run there).
- **Build trouble on Windows (task 101):** if `scripts/build_native.sh` fails in Git Bash with "El sistema no puede encontrar el archivo especificado"
  (scons cannot start the compiler), run the venv's `scons.exe` from PowerShell with `C:\ProgramData\mingw64\mingw64in` first in `PATH` (`platform=windows
  arch=x86_64 use_mingw=yes target=template_debug precision=double custom_api_file=...`, `GODOT_CPP` the double clone). With the editor open the dll
  is locked: rename it (`locked_*.dll.bak`, ignored by git) and link the new one under the old name.
- **After any change to the C++, rebuild and compare**: `scripts/build_native.sh`, then
  `planet_lab.tscn -- --native-check --earth` (`NATIVE_CHECK PASS`, part of `scripts/planet_check.sh`). The
  library must match the engine's precision: the standard editor needs the single library, the custom
  double build in `E:\Godot\double` needs the double one (`--double`, see the folder's README: godot-cpp
  master and the engine's own API dump), or the engine crashes on load. Rebuild both after a C++ change.
- Keep the native and the GDScript maths the same: the numbers (noise settings, constants) are handed over
  from GDScript in `setup`, never copied. Planets must be the same on every engine build: do not use
  `randf` / `randf_range` for anything that shapes a planet (the double build draws other numbers; use
  `rng.randi()` as `PlanetTectonics._between` does).

- **Native first for the planet (the user's rule, 2026-10-19).** New computation for the planet and its plants (noise,
  grids, placement, meshes, selection, anything that loops over many points or builds arrays) is written in C++ in
  `native/planet_crust` from the start, not in GDScript: converting to native has repeatedly made planet code several
  times faster (plant meshes 7.5x, placement and selection, climate setup). GDScript stays for what only the engine can
  do: creating and freeing nodes, materials and shaders' parameters, UI and menus, input, and the orchestration that
  calls the native classes. Rules for doing it: measure first (`PLANET_TIMING=1`, the tile timings in
  `AGENT_TASKS/073`); hand numbers over from GDScript in `setup`, never copy constants; make the native method pure (no
  engine state, callable from worker threads); return packed arrays, not many small calls; keep a short script
  fallback only where the library may be missing (a machine that has not built it yet) and say so in a comment; add the
  class to `register_types.cpp`, rebuild both libraries (single and `--double`), and add or extend a check. Do not port
  scene/UI code, one-off tools or the flat world.

- **What the native conversion taught** (details in `docs/planet_lessons.md` section 10): measure first; the engine's
  `RandomNumberGenerator` is PCG32, so a native port with the same constants reproduces it exactly; the frame is GPU-bound
  in play, so the GPU is only for idle moments (the open map: `PlanetCloudGpu`, one thread owns the local
  `RenderingDevice` and warms the shader up after loading); a native crash prints nothing, so run the full
  `scripts/planet_check.sh` after every native change and bisect with `UtilityFunctions::print`; rename a locked
  `bin/*.dll` to `.dll.old` before rebuilding while the editor or a game runs; run `godot --headless --path . --import`
  after adding a `class_name` script; write multi-line edit scripts to a file instead of a shell heredoc; keep lab and
  check files under 1000 lines (`tests/manual/planet/planet_lab_checks.gd` takes the overflow).

Blender work (headless scripts, MPFB humans, skin, glb export): read and extend `docs/blender_workflow.md`; the active handoff is `AGENT_TASKS/102_parametric_humans.md`.

Clothes (garment recipes, the builder, the cloth labs; task 103): read `docs/blender_workflow.md` "Garments" first, and the designs in
`docs/superpowers/specs/` (`2026-11-26-garment-recipes-design.md`, `2026-11-27-crotch-and-sleeve-taper-design.md`). Fit is made by general rules in
`tools/blender/garments/fit.py` that apply to every garment (groin bridge, sleeve taper, stiff bridging, lip clearance), with recipe overrides: change
the rule, not one garment, rebuild every outfit and run `tools/blender/garments/test_build.sh`, `scripts/humans_check.sh` and `scripts/cloth_check.sh`.
No flat, painted surfaces on clothes and gear (the user: "it must not, we must use SPOM"): every material's surface detail (a weave, leather grain,
a lace, a rope, rings of mail, a stitch line) has real depth - parallax occlusion with its own shadows (SPOM) in the shader, as
`human_clothes.gdshader` (weave) and `human_leather.gdshader` (crease network) do, or real geometry (the shoes' twisted ropes, the sole layers).
A colour-only pattern on a plain surface is not acceptable, even on small parts. Check new surfaces close up in low light and with the body lab's
bump heatmap.
Every garment, shoe or piece of gear is also checked from all round and from above and below, and looking into each of its openings (into a
shoe from above, up a sleeve, under a hem, into a neckline): its inside must be drawn - inner walls, a shoe's inner floor - and nothing may show
through to the ground or the background (the user, from above into a shoe: "the 'floor' is invisible, i see the grass below"). With the foot
or limb inside and, where the lab allows, with the body hidden.

Eyebrows, eyelashes and eyes are generated by native code (`HumanBrows`, `HumanEyes`; no stored glbs; see `AGENT_TASKS/105_generated_brows_lashes.md`). The saved character becomes the player through
`HumanAvatar` (`characters/human_avatar.gd`, `AGENT_TASKS/106_character_to_planet.md`).

Parametric humans (task 102): the bodies (male/female MPFB, six blend shapes for height, weight and muscle), underwear, eyes, brows, lashes, a Mixamo rig that follows the sliders, and native head hair.
The runtime parts are C++ in `native/planet_crust/src` (`HumanHair`, `HumanRig`, `HairSway`, registered in `register_types.cpp`); the Blender generators are in `tools/blender/` (`make_bodies.py`, `make_rig.py`,
`make_eyes.py`, `make_face_hair.py`, `make_underwear.py`; the eye landmarks in `tools/blender/landmarks/`); labs `tests/manual/humans/human_body_lab.tscn` (sliders, colours, hair) and
`human_rig_lab.tscn` (rig, poses, a retargeted Mixamo walk; `--face --sweep=40` for a close-up video). Run `scripts/humans_check.sh` (`--render` also draws the rig lab and fails on a shader error) after any change to
those classes, the shaders `shaders/human_*.gdshader` or the generators; it needs the native library built for the engine's precision (all four are built from PowerShell when Git Bash cannot start the compiler: see "Build trouble on
Windows" above). Details, measurements and open items: `docs/blender_workflow.md` and the task file. Runtime logic for humans is written in C++, not GDScript (the labs and checks are GDScript).

There are no unit tests. Persistent acceptance scenes live under `tests/manual/<domain>/`.
Temporary capture scenes may use `tests/manual/_<name>_demo.tscn` but must be removed before commit.
Run visible verification scenes in the background on the second monitor (`--windowed --screen 1`, no focus). Preserve any existing `override.cfg` when setting `display/window/size/no_focus` temporarily.
After launching a verification scene, stop the game before handing control back to the user.
Launching without taking the user's focus or pointer (measured with `GetForegroundWindow`/`GetClipCursor` while the user was in a game): run the NON-console `Godot_v4.8-stable_win64.exe`
(the `_console.exe` opens a console window that steals the foreground), with a temporary `override.cfg` (`[display]` / `window/size/no_focus=true`, deleted right after), `--windowed --position 2000,100`
(monitor 2 starts at x=1920). Do not use `-WindowStyle Hidden` (the game window then never shows: black/invisible) and do not set the no-focus flag at runtime (same result). The game captures the mouse
in `Player._ready`, which clips the user's pointer to the window: with `--ik-tune` that capture is skipped. Without a console there is no stdout: use file or `--ik-tune-*` hooks to read results.

Use `godot --doctool` before web search for exact Godot APIs. This binary's XML has reliable class,
method, property, and inheritance data but empty prose descriptions; use primary web sources only
when explanatory prose is needed.

Use `rtk` (<https://github.com/rtk-ai/rtk>) for routine noisy Git/search output, but use raw output
for instruction files, exact numeric traces, failing checks, and final pre-commit diffs. Rerun any
filtered failure raw.

`codegraph` (<https://github.com/colbymchenry/codegraph>) is a local, pre-indexed code-graph MCP
that supports OpenCode and cuts discovery tool calls/tokens - candidate for token efficiency (see
`AGENT_TASKS/archive/026_token_efficiency_workflow.md`). Caveat before adopting: its supported
language list excludes GDScript, so it will not index this repo's gameplay code; re-check that list
before relying on it.

Every `godot ... >"$log_file" 2>&1` line in a `check_foot_ik*.sh` script must end with `|| true`
before its own `if rg -q ...` diagnostic block. Without it, a failing scene's nonzero exit trips
`set -e` and kills the whole script silently, before that check's own failure ever prints -
hiding the real suite status instead of reporting it. This bit an entire exhaustive run for
some time before being noticed and fixed; keep the pattern on any new check added to these
scripts.

## Logs and live debugging

Large traces must be redirected to files and summarized afterward; never print multi-megabyte JSONL
or full regression output into the conversation. Use `scripts/trace.sh`:

- `--summary` for totals;
- `--anomalies` for grouped defects;
- `--changes-only`, `--feet`, `--bones`, and `--arrows` for compact inspection;
- `--last-n 0` for the complete capture (the default final 40 frames can hide a recovered defect).

For schema-aware questions over a JSONL capture (worst frames, clip episodes, toe-in-tread,
a swing-state window, flat-vs-stair joint smoothness), use `scripts/trace_query.py` instead of
printing frames - it emits a few compact lines and never the raw trace. See
`AGENT_TASKS/archive/026_token_efficiency_workflow.md`.

Foot IK v2 traces (`user://foot_ik_v2.jsonl` live, `user://foot_ik_v2_check.jsonl` headless
checks - they never overwrite each other) are read with `scripts/trace_v2.sh` (GDScript, no
Python): `--segments`, `--tips`, `--released`, `--body`, `--frame N`, `--check`, `--from/--to`.
Do not write inline Python to analyze traces or edit files; if a field is missing, add a flag
to `scripts/analyze_v2_trace.gd`. A v2 trace line carries its `run_id`, wall-clock `time` and
`mode`, so copy a live trace out before running any headless check anyway.

`trace_query.py angular --compare B.jsonl` reports per-joint per-frame rotation change
(mean/p95/max/jerk in deg/frame) so flat vs stair can be A/B'd in one command. Capture the two
sides with the marker recipes: `user://foot_ik_flat_forward_marker` (flat 3.2 m/s walk) and
`user://foot_ik_stair_walk_marker` (0.35 m staircase), copying `user://foot_ik_controlled.jsonl`
to `/tmp` after each run. Do not rebuild a one-off joint-angle analyzer. Baseline: flat walk
tops out near 18 deg/frame; on stairs the *planted* leg's constraint-regime handoff
(`clamp_negative_knee` -> `constrain_knee_direction` -> `solve_to_support`) produces 40-180 deg
single-frame leg spikes - that handoff, not swing speed, is the stair jank to fix.

Before running any Foot IK harness after the user asks to inspect the latest live log, preserve
`user://foot_ik_controlled.jsonl` under a timestamped `/tmp` name. Harnesses share and overwrite this
rolling trace. Marker files under `user://` can also alter later headless runs; remove temporary Foot
IK walk/spin/stair markers before trusting regressions.

Treat compact anomaly output as a starting point, not proof of correctness. Inspect state changes and
the raw/smoothed/final values behind the visible symptom. Add state-invariant regressions when a
summary can look clean despite inconsistent ownership—for example, a released idle foot must not
retain the side-key target latch.

`foot_ik_preview.tscn`'s debug overlay runs a live foot/geometry penetration check every physics
frame during ordinary manual play (`foot_ik_clip_indicator.gd` +
`tools/foot_ik/foot_ik_live_penetration_monitor.gd`): a real clip (not automated-test-only) shows a
big red marker at the exact point and prints one throttled `[FOOT_IK_CLIP]` log line per episode.
Check this before building new clip-detection instrumentation from scratch for a live-reported
clipping bug. A separate, much more precise per-vertex-mesh-vs-floor checker already exists too
(`tests/manual/foot_ik/foot_ik_live_penetration_check.gd`, opt-in via the
`user://foot_ik_penetration_check_marker` file) - useful to cross-confirm a real finding is not a
box-approximation artifact, but it raycasts every skinned mesh vertex every physics frame and
**causes a severe FPS drop if left on during ordinary interactive play**. Only enable it for a
short, isolated (ideally headless) test, then remove the marker file immediately after.
Its ray-based `sample()` checks only the collider under the root; zero there does not clear a toe
inside a neighboring higher tread. Use `sample_box_transform()` against nearby real box colliders
for adjacent-riser evidence. Match clip events by their logged frame/joint, never nearest root.

The manual-test scene scripts under `tests/manual/foot_ik/` (`foot_ik_debug_overlay.gd` especially)
sit at the project's max-file-lines cap essentially permanently. When adding any non-trivial new
tool/gizmo to one, split it into its own small owned-object file from the start (see
`foot_ik_debug_markers.gd`/`foot_ik_clip_indicator.gd`) rather than inlining it and then discovering
the cap is blown.

`foot_ik_preview.tscn` runs several unrelated test characters/scenarios (automated stretch checks,
animation comparisons) in the same scene tree as the one manually-controlled player. Any live
`print()`-based instrumentation keyed only by `side` will interleave with all of them - filter by
frame/skeleton identity, or expect noisy, hard-to-read output, especially in the first ~100-150
frames before automated setup finishes. **Filtering by root x/z is not enough**: the 0.35m stair
walkers spawn at the same `x` as the controlled player (~15.0) and run the same code, so a
"two passes per frame" or "the monitor sees a clean pose" reading can silently be a *different
character*. Key every debug print on the skeleton instance id and/or the actor node path. On this
scene there are ~10 characters, one `_process_modification_with_delta` call each per physics frame -
it is not multi-pass.

Before trusting an A/B on the shared Godot user dir, know that it is **per project name** and shared
across every run: accumulated `user://` trace files contaminate later scenes (a fixture that fails
deterministically there can pass cleanly at committed HEAD). Reliable method: copy the tree to a
scratch dir, rename `application/config/name` in `project.godot` so Godot uses a fresh `user://`,
`--import`, then run. `git stash` A/B inside the shared dir gave misleading results (see 025).

Logging must be bounded and cheap. `foot_ik_trace_writer.gd` appends records and compacts
periodically; do not rewrite a multi-megabyte window every frame or emit unbounded editor output.
`foot_ik_controlled.jsonl.time` is animation time, while `render_fps` is the performance field.

## Repository conventions

- Use static typing, snake_case files/functions, PascalCase nodes/scenes, and `&"action"`
  `StringName`s for input actions. Never hardcode keys.
- Prefer composition: reusable behavior is a child node in `components/`; signals go up and calls
  go down.
- Keep scenes beside their scripts. For hand-edited `.tscn`/`.tres`, `load_steps` equals all external
  and subresources plus one.
- Environment scenes remain player-agnostic; game scenes compose environment plus `player.tscn`.
- Reusable authoring tools belong under `tools/`; durable acceptance harnesses under `tests/manual/`.
- Physics layers: 1 world, 2 player, 3 damageables, 4 interactables, 5 projectiles,
  6 AI perception. Player collides with world; interaction ray mask is world + interactables.
- **Scene names end in a suffix that says what the scene is for** (decided 2026-12-14; scenes made before it are renamed to match step by step, see the list at the end of this bullet).
  A new scene takes one of these:

  | Suffix | What it is | Rule |
  |---|---|---|
  | `_check` | An automatic test that plays by itself and prints one `X_CHECK PASS/FAIL` line | Run by a script in `scripts/`, headless; no keys, no UI to use |
  | `_lab` | An interactive scene to tune or try something by hand | Has debug keys or UI. May also have a `--something-check` mode: the suffix is its MAIN use, and the mode is named in the script that runs it |
  | `_viewer` | Looks at an asset or a result, nothing is played (was `_view`, `_preview`, `_comparison`, `_gallery`, `_reel`) | Camera and data only |
  | `_playground` | A free-roam area with several stations | `general_playground` |
  | `_capture` | Records video or screenshots, judges nothing | |
  | `_editor` | An authoring tool | Lives under `tools/` |

  A scene that is both a lab and a check stays `_lab` (a lab with a check mode) unless the check has to run on its own scene: then it is split into a `_lab` and a `_check`.
  Renaming a scene means moving its `.gd` and `.uid` with it and fixing every reference in `scripts/*.sh`, AGENTS.md, `AGENT_TASKS/` and `.gd` files in the same commit, then running `scripts/check.sh` and
  the parse check. Not yet in the pattern (to rename): `*_view`, `*_preview`, `*_comparison`, `*_test`, `*_probe`, `*_sweep`, `*_stats`, `*_shot`, `*_session` and the single-word ones in `tests/manual/`.

## Godot and animation gotchas

Godot 4.6.2 can segfault if an `AnimationLibrary` attached to a currently crossfading
`AnimationPlayer` is mutated. Stop the player immediately before adding lazy-baked animations.
Character Editor adapters must disable `PlayerBody.autoplay_default_animation` before the body enters
the tree; do not start gameplay idle and then stop/seek/deactivate it from the editor's `_ready()`.

`SkeletonIK3D` is a dead end in Godot 4: it is deprecated ("may be changed or removed") and can
silently do nothing - `is_running()` returns true and `influence` is 1.0 while it applies no
`bones_global_pose_override` at all, so an IK-driven pose never moves and the failure looks like a
frozen limb rather than an error. Do not start new leg/hand IK on it; solve the bones directly
(`Skeleton3D.set_bone_global_pose` + an analytic two-bone solve) or reuse the project's own solver.
When porting a Godot 3 project with `--convert-3to4`, the converter still leaves `intersect_ray(from,
to, [node])`, `get/set_bone_custom_pose`, and a user `var velocity` on a `CharacterBody3D` broken;
`CapsuleShape3D.height` also changes meaning (total height in 4.x vs cylinder-only in 3.x), which
silently sinks a character into the floor.

`SkeletonModifier3D` can evaluate more than once per physics tick, including `delta == 0` refreshes.
Do not skip the whole zero-delta pass: gate only time/history advancement, then reapply cached output
so whichever pass runs last still exposes the final pose. Headless and live call patterns can differ,
so changes in this area require live confirmation.

CSGBox3D collision (and other CSG shapes) is not registered on the very first physics frame after
scene load; a `PhysicsDirectSpaceState3D` raycast or `intersect_point` run at frame 1 silently
finds nothing even where solid geometry exists. A one-off diagnostic script that spawns a
character and immediately probes the physics space will get false "no collision" results -
settle at least ~30 frames first, or reproduce the same settle/hold history the real bug needs
anyway (see the Foot IK ownership rules below on why a cold spawn often doesn't match a live
repro's state either).

`CSGShape3D.use_collision = true` always bakes a concave `ConcavePolygonShape3D` trimesh for
its collider, even for a plain box - never a cheap convex primitive. This is invisible in
script-side timers (Foot IK's own `solve()` cost, `Performance.TIME_PROCESS`) because the extra
cost is inside the physics engine's own collision query; it shows up only as an elevated
`Performance.TIME_PHYSICS_PROCESS` (`physics_ms`), especially when many raycasts/character
controllers repeatedly query the same CSG box (e.g. every foot of every nearby Foot IK
character, every physics frame). If a CSG box exists purely to be a physical platform/ground
contact, give it a sibling `StaticBody3D` + `CollisionShape3D(BoxShape3D)` instead and set
`use_collision = false` on the CSG node - see `FootIKStairSurfaces.finalize_authored_box()` and
[012](AGENT_TASKS/012_foot_ik_ramp_cross_slope_penetration.md)'s "Preview-scene FPS drop" section
for a full writeup of the symptoms this produces (fps collapsing to single digits specifically
near the affected geometry, fully recovering elsewhere, with CPU-side process/solve timers
staying flat and misleadingly innocent throughout).

`HeightMapShape3D` (Jolt) splits every cell along one fixed diagonal (p10-p01, i.e. top-right to
bottom-left in x/z). A terrain mesh that picks its own diagonal per cell ("ridges stay crisp") disagrees
with it in about half the cells, 10-40 cm on rough ground, so the capsule and Foot IK stand on a surface
that is not the visible one and the feet look like they float or sink even when IK is perfect. Always
split the mesh (and any height lookup that places things) the same way; `world_surface_check.tscn`
guards it. When "IK looks bad on terrain", compare the visible mesh to the collider before touching IK.

Any retry/search loop that runs from `_process`/`_physics_process` needs a cooldown on failure,
not just a success-path exit. `FootIKGroundSampler._request_overheight_split_safe_zone` re-ran
a ~6500-raycast ring search every single physics tick whenever the search failed to find a
valid point, because the only gate was "do we already have a valid cached target" - a
perpetually-failing search never caches anything, so it re-triggers forever with zero backoff.
Symptom was identical in shape to the CSG-collision gotcha above (fps collapsing to single
digits near specific geometry, `process_ms` staying flat and innocent, only `physics_ms`
elevated) but persisted indefinitely instead of a few frames, and only during idle animation
near a support-height difference - see
[014](AGENT_TASKS/014_foot_ik_preview_scene_fps_collapse.md) for the full trace (a live A/B
- "disabling this system fixes it" / "changing animation state fixes it" - is what actually
found it; a GPU trace had earlier pointed at a real but much smaller, unrelated startup cost
and was wrongly treated as the whole answer). Any future search-with-fallback loop in this
codebase should cache an explicit "don't retry until frame N" cooldown on the failure path,
the same shape as `_landing_grace_time` or this fix's `split_safe_retry_after_frame`.

Procedural bone corrections belong in `SkeletonModifier3D`, not an ordinary node's `_process()`.
Snapshot all base animation poses before changing an ancestor chain. When a paused tuning UI changes
modifier data, call `Skeleton3D.advance(0.0)` to refresh the rendered result.

For animation-derived gaits, compare the **whole** final skeleton against the source across every
frame before replacing a leg chain: matching shoe rotation alone can still put the toe through the
floor or leave both feet floating. Test final skinned shoe vertices, not just foot/toe bone origins.
Build/retarget references on a private skeleton (the retargeter may pose its target). A flat-ground
pelvis clearance offset cannot rescue a stair clip whose phase, root travel, and tread geometry do
not align; measure the unmodified source against the intended terrain first. See
`docs/procedural_walk_experiment.md` for the lab evidence and checks.

`AnimationPlayer.play()` can select a clip before its pose is applied. Gameplay autoplay must publish
that first pose before a zero-delta modifier refresh can cache the imported pose as animation history.
Initial grounded placement must initialize pelvis, targets and legs together; borrowing a loop-seam
release or interpolating from an unrelated imported pose can drag feet through the starting terrain.

Animation loop resets are real discontinuities. Before fixing a periodic seam snap, read
`docs/known_issues/animation_loop_reset_seam.md` and use the existing discontinuity suppression.
Compare final bone quaternions, not Euler angles, which can jump between equivalent decompositions.

Retarget complete deforming chains, including fingers. Never copy raw local deltas or world-space
swings directly between rigs; convert through source and target parent rest frames. The synchronous
implementation is `_humanoid_retarget_local_pose()` in `player_body.gd`. Preserve source loop modes;
only explicit gameplay aliases may force looping. Make controller-driven clips in-place and keep
presentation-only comparison offsets out of gameplay animation data.

Godot actor forward is local `-Z`; horizontal yaw toward a direction uses
`atan2(-direction.x, -direction.z)`. Configure asset-facing offsets on visual children, not on AI,
collision, or navigation parents.

`AnimationNodeStateMachine` has no working `start_node` property in Godot 4.6.2 (assigning it errors
"Invalid assignment" for both `String` and `StringName` - only `states/Start/...` sub-properties
exist, found via property-list introspection). Node-add order does not determine the initial state
either; observed starting on the same state regardless of insertion order. A `Start`→state transition
with `ADVANCE_MODE_AUTO` also had no effect. What actually works: call
`(anim_tree.get("parameters/playback") as AnimationNodeStateMachinePlayback).start(&"StateName")`
explicitly - but only after `AnimationTree` has processed at least one real frame (a physics frame if
using `_physics_process`); calling it synchronously right after building the tree (same call, before
any frame ran) silently does nothing since `parameters/playback` isn't live yet. Defer the forced
start to the first `_physics_process`/`_process` tick instead of doing it at tree-construction time.

**Retargeting a new source skeleton (ALS, other packs): check the bone names the map assumes, then check
a hand.** `HumanoidRetargeter` finds each rig's rest facing from the hips, head and clavicles by name;
`PlayerBody.BONE_MAP` says `Head`, ALS says `head`. A name that is not found gives a facing 180 degrees
wrong, and the arm IK then mirrors the arms (left hand on the right side) while the legs look fine.
After retargeting any clip, print the hands/feet relative to the hips at 4 phases and compare with the
source clip (left hand must keep the sign of its source side, opposite the same-side foot's swing);
`PlayerTempWalk` shows the fix (use `head` for ALS). `match_arm_positions=false` leaves the arms in a
T-pose, so it is not a workaround. Walk playback on the stairs is clamped into one band for every clip, so
clips with different loop lengths stepped at different rates; `stair_cadence_match` (Body node, 0..1)
scales the band by loop length. `scripts/check_foot_ik_v2.sh` has per-direction vibration checks (floor,
stairs up/down/backward/45/sideways) built on `trace_v2.sh --snaps`, whose "IK jerk" column is the
per-frame change of what the IK adds to the animated foot (judge the IK by that, not by raw foot speed:
strafe clips already swing the foot ~14 cm per frame).

**Mixamo (and other root-motion) clips: check the hips travel axis.** `HumanoidRetargeter.make_clip_in_place`
removes the hips' X/Z travel assuming local Y is up, but this rig's hips have Z up and Y forward, so a Mixamo
forward walk kept its travel: the body walked ahead then snapped back at the loop. `PlayerTempWalkNative.in_place`
finds the up axis from the parent's rest basis and removes the other two (and returns the clip's walking
speed in m/s). A forward walk is played at `ground_speed / WALK_REF_SPEED` (1.6), so a clip with shorter steps
looks fast at the game's 3.2 m/s: `PlayerTempWalkNative.PLAYBACK_SCALE` slows it (the user picked 0.575 for the
Mixamo walk, feet slide a little). **The player currently walks with the Action Pack Mixamo `walking.fbx`
(`player_temp_walk.gd` loads it, `PlayerTempWalkNative` holds its speed and rules, not UAL1 `Walk`); headless checks still use the UAL walk on purpose
(`DisplayServer` is headless), so when this becomes permanent, move it into `UAL_GAMEPLAY_CLIPS`/the library
build properly and re-baseline the vibration and comparison limits in `scripts/check_foot_ik_v2.sh`.**
Tried and rated by the user: ALS `Walk_F` (arms need the `head` fix), UAL1 `Walk_Formal`, UAL2
`Walk_Carry` and zombie walk (all fine); the Mixamo walk was the pick.

**A foot must never hover (user rule, after playing Uncharted 4, 2026-10-11).** Uncharted 4's IK only
covers small steps; past that the character slides to a safe zone where both feet have ground (or falls if
pushed). v2 does the same: a resting foot with no ground within reach reports `FootIKV2Modifier.ledge_push()`
(horizontal, away from the void) and `PlayerLedgeNudge.nudge` (called from `player.gd` before the v1-driven
`_nudge_to_ledge_safe_zone`, which it replaces whenever v2 is installed) slides the capsule 1.2 m/s that way
until both feet are planted. Do not "fix" a hovering foot by squatting (the 0.40 m pelvis drop was the older
bug) or by letting the foot keep the animation height. The stairs-edge check now requires float <= 4 cm.

## Gameplay architecture

`playground.tscn` composes `test_room.tscn` plus `player.tscn`; the nature sandbox follows the same
environment-plus-player structure. `HumanoidActor.character_scene` configures visuals only; shared
collision, navigation, perception, health, and animation stay on the actor.

`NPCController` stores disposition and behavior but does not execute movement, perception, animation,
or attacks. Damageable actors expose a child named `Health`. Weapon components discover and damage
that component; animation owns timing, not health arithmetic.

Every interactable collider has a child node named exactly `Interactable`. The player ray selects it,
the HUD shows its prompt, and the owner handles its `interacted` signal. Do not add proximity-only
action labels that can disagree with the ray-selected action.

Items are `Resource`s shared by world pickups and inventory. Catalog definitions are authoring data,
not ownership. Held visuals use `BoneAttachment3D`; gameplay aim rays and flashlight illumination stay
camera-driven.

Actions keep priority until their animation finishes. Effects occur at explicit normalized contact
points and query the world then, not when input begins. Recovery begins from `action_finished`.
Actions that temporarily own velocity must explicitly return it at their state boundary.

## Character and outfit tools

Use `tools/character_editor/character_editor.tscn` for reusable pose, rig, attachment, and animation
inspection. The complete MCP/CLI contract and live bridge are in `docs/character_editor_mcp_plan.md`.
Inspect poses from several angles and let clips play through transition-in before judging them.

Do not evaluate an autogenerated rig from the isolated mesh alone. Compare it with the matching T/A
pose reference and anatomical landmarks. `Root` is a ground-level technical control, not the pelvis;
anatomy starts at `Hips`.

Pose presets use schema 3 with an ordered `attachments` array; schema 2 remains readable. A two-handed
item is one prop on its primary hand plus an off-hand contact/IK constraint, never two prop copies.

Outfit work is specialized and documented in `AGENT_TASKS/006_per_surface_outfit_fitting.md`.
Preserve its core boundaries: position-welded components are user-facing pieces; raw index islands
are internal topology detail; seams and thick shells must move coherently; rigid articulated garments
need bone-aware alignment rather than arbitrary per-vertex projection. Keep the source-backed compare
copy outside mutable editor mesh state. Do not revive rejected proximity body masks without a new
coverage model.

`tools/retarget_cli.gd` is a standalone, headless CLI for retargeting one animation clip from an
arbitrary source skeleton onto any catalog character via `HumanoidRetargeter` - no live editor/
`mcp_bridge` round trip needed, unlike `character_editor.gd`'s own "Import Character..." flow (that one
copies through the live MCP bridge specifically to trigger a real editor reimport). Useful whenever a
source FBX/GLB is already a plain imported `res://` resource. `HumanoidRetargeter`, `CharacterCatalog`,
and `CharacterEditorRigHandler.auto_map()`/`full_map_from_prefix()` are all plain `static`/UI-free
functions, safely callable from a bare `extends SceneTree` script - only the asset-copy-and-reimport
step actually needs the live editor.

A source rig sharing player_body.gd's `BONE_MAP` naming convention (`pelvis`, `clavicle_l`, ...) is not
guaranteed to match it bone-for-bone: one real UE-Mannequin export had a lowercase `head` bone where
`BONE_MAP` expects capitalized `Head`. A source bone simply missing from the map is skipped harmlessly
by `retarget_clip`'s per-bone loop, but `head`/`hips`/shoulder entries feed its *required* facing/height
computation and hard-crash with a `-1` bone index if they don't resolve - diff every `BONE_MAP` key
against the actual imported skeleton before trusting a new source works, rather than assuming the
existing map is complete for it.

Copying an `Animation`'s own track paths onto a *different* `AnimationPlayer` is not automatically safe
even when both share the same skeleton's bone names: paths are relative to the player's own `root_node`
(commonly `..`, its parent - not the player itself), and two different Unreal FBX exports of the "same"
character (a mesh-bearing export vs. an animation-only one) can nest `Skeleton3D` at different depths.
A path that resolves on the source silently fails to resolve on the target (a per-track console
warning, not an error, and the target simply doesn't animate) unless every track's path is rewritten
against `player.get_node(player.root_node).get_path_to(target_skeleton)` first - not
`player.get_path_to(target_skeleton)`, which is a subtly different and silently wrong path here.

## Foot IK and movement

**v1 is gone (2026-10-26): Foot IK v2 is the only foot IK, in every scene.** `PlayerBody` installs it with each character (`actors/player/foot_ik_v2/foot_ik_v2_install.gd`, `install(body, skeleton)`, idempotent). `PlayerFootIKModifier`, `actors/player/foot_ik/*` (except `foot_ik_recorder.gd`), `tests/manual/foot_ik/*` (except `foot_ik_trace_writer.gd`) and the v1 `scripts/check_foot_ik*.sh` were deleted (recoverable from git history before that commit); the v1 paragraphs below are history, and file names in them no longer exist. Check v2 with `scripts/check_foot_ik_v2.sh`, and on the planet with `planet_lab.tscn -- --ik-soak=SECONDS` (AGENT_TASKS/093).

**Foot IK v2 is the reduced, bug-free rewrite of v1 - prefer it.** The user judged v2 "so much better" than v1 on the procedural world terrain (2026-10-15). v1 has many special cases and known bugs; do not port v1 behaviour into v2, and new levels should install v2 (`FootIKV2Install.install(body, skeleton, body._foot_ik_modifier)`, preload the script). Debug any scene with `FootIkRecorder` (child of the Player): F10 records to `user://foot_ik_live.jsonl`, F11 marks a bad moment; it measures ankle/toe height above the real ground from outside, so it works for v1 and v2.

**Foot IK v2 lessons (runtime `actors/player/foot_ik_v2/`; the v2 lab AND the procedural world (`levels/procedural_world.gd`) install it, every other scene still runs v1; labs `tests/manual/foot_ik_v2/`, handoff `AGENT_TASKS/035`, open hard bug `036`).** Read bone poses
from the modifier's published `final_pose`, never from a node's `_process()` (stale by 12 cm+). v1
re-enables itself on every landing - use `set_debug_enabled(false)`. The player's ledge safety pushes
the root at 3 m/s while airborne (`landing_correction_speed`); the lab zeroes only that. The game pins
the body to the capsule, so the stair "hover" only moves the camera; smooth the body in the modifier.
Foot skating on stairs is a speed vs clip-step-rate mismatch (gameplay speed), not an IK bug. Stairs
sit at x = +5/+10/+15 in the lab; the 0.35 m stairs cannot be climbed at stair speed. `player.gd` and
the lab are both at the 1000-line lint cap.

**Foot IK v2, stair shake (walking UP was shaky, DOWN smooth) - what was actually wrong.** Compare
up vs down in the live trace before touching the IK: (1) the capsule snaps DOWN ~5 cm right after
each step-up climb (`apply_floor_snap` / `move_and_slide`) and the camera hover never absorbed it, so
the camera stepped back 3-6 cm per step: `player.gd` now feeds that snap into
`PlayerStairControllerNative.camera_snap_y` (camera arm only). Do NOT put it in `hover_offset_y`: that also
feeds `has_recent_transition()` / the body balance offset and re-timed the IK into a foot toe-lift
flicker at stair020 step 1 (suite fail). (2) the capsule velocity stalls to 0 for ~3 frames at every
step, so the modifier read "standing still" and dropped the pelvis at 2.5 cm/frame: `_moving_hold`
keeps "moving" for 0.3 s. (3) the moving pelvis drop grew slowly but was released fast (a 6 cm
sawtooth per step): while walking (not jumping) it now releases at `moving_pelvis_rate`; a slow
release on JUMPS breaks the "jump on the 45 deg ramp keeps the pelvis up" regression.
Other v2 lessons this session: the knee bend follows the FOOT (`KNEE_FOLLOWS_FOOT` 0.1), not the
animated knee (it swayed 11 cm side to side over a planted foot); 0.5+ breaks the `dz=-0.12` sweep.
A trailing foot out of reach now blends toward the reachable point (`foot_ik_v2_reach_blend.gd`)
instead of releasing in one frame (a 50-120 deg foot snap on a flat walk). A joint speed cap or an
eased release of the IK correction is NOT an option: it makes the foot lag its target and clips or
floats (tried at 6 and 12 deg/frame). Debug tools: `foot_ik_v2_joint_flash.gd` (red sphere on any
leg joint that turns more than the walk animation's own per-frame max x1.5, and on spine/shoulders/
arms over 6 deg; headless prints `[JointFlash]`), the trace has shoulders/arms and `camera_snap_y`.
The lab's `--foot-ik-v2-check` teleports the body: ignore turns across a > 0.5 m jump. macOS has no
`timeout`; `sed` cannot insert `\n`/`\t` in `c\`/`s` replacements - use the Edit tool.
v2 perf: measure with `--foot-ik-v2-perf` (per-part usec). The big costs were per-frame vertex work
and a fresh `PhysicsRayQueryParameters3D` per ray; the skinned sole lives in `foot_ik_v2_sole.gd`.

Foot IK tuning lab (the stairs walk up, changing IK values live): `godot --path . res://tests/manual/foot_ik_v2/foot_ik_v2_session.tscn -- --from=4 --to=4 --cam-feet-flip --ik-tune --walk-frames=420`
(`tests/manual/foot_ik_v2/ik_tune_panel.gd`). Sliders set the native knobs through `FootIKV2CoreNative.set_tunable(name, value)` (the `tenv()` lookup in `foot_ik_core_native.cpp` reads a set value before the
environment variable; every experiment knob is listed in the panel's `KNOBS`). Pause / Play / Tick -1 / Tick +1 / scrub bar: going back restarts the scene and replays to that tick with the knobs as they are (the walk is
scripted and repeatable). Slow motion (default 1/24, like the videos) steps ONE game tick every slow/60 s of real time with the tree paused in between; never use `Engine.time_scale` for it (the engine keeps stepping
physics and each tick shrinks, so tick counts, the walk length and the cloth step all stop matching the recordings), and `Engine.time_scale = 0` does not pause physics either. Pausing also freezes the nodes that are
`PROCESS_MODE_ALWAYS` (the player's AnimationPlayer is, for the debug menu preview), or the character keeps moving while the cloth stops. The first 60 ticks run before the first pause: the character is still dropping
and the cloth settling until about tick 42, and a pause earlier than that shows the clothes off the body. Camera: drag to orbit the feet, wheel to zoom. The climb is ticks ~42-270, the run ends at the top edge (~302).
Every tick played one per frame (Play, Tick +1, the last 30 ticks of a seek, the "Record to end" button) is RECORDED in `ik_tune_panel.gd` (`rec`: skeleton pose, body, debug markers, heel-to-tip lines, overlay text; `_snapshot` / `_apply`):
Tick -1, Tick +1, the bar and Play inside the recorded range just show the recording (instant). The clothes cannot be rewound, so they are hidden (and the skeleton modifiers switched off) while a recording is shown,
and come back at the live tick. Changing any slider deletes the recording (another value, another walk): the next jump to an unrecorded tick reloads the scene and re-runs it (~5 s, with the 3D view off to go faster).
The session runner is paused with the tree between ticks, so the overlay text is written into its label by the panel (`_show_detail`). Test hook: `--ik-tune-replaytest=DIR`.
`tools/ik_replay/make_replay.py VIDEO TRACE OUT.html` builds a read-only replay page (video + slider + per-tick trace numbers). Test hooks: `--ik-tune-selftest`, `--ik-tune-run`, `--ik-tune-log`, `--ik-tune-pshot=PATH`, `--ik-tune-play=DIR`.

For stair-specific Foot IK iteration, use `tests/manual/foot_ik/foot_ik_stair_lab.tscn` - the
focused harness for the current stair work (see `AGENT_TASKS/030`). It records the real Player
walking floor -> stairs -> top landing, then lets you scrub/step/reverse/slow it, with per-foot toe
trails and toe spheres (blue right / purple left), a red clip sphere at any penetration, an editable
step height (Rebuild + Record), and a per-frame log at `user://foot_ik_stair_lab.jsonl` (frame,
root, yaw, worst joint delta local+world, clip, per-foot ankle/toe/owner/adj/swing). `foot_ik_preview.tscn`
remains the broad multi-character stress harness; the lab is the single-stair case - do not confuse them.

**The stair clip (025) and the stair joint jank (028) are one mechanism, not two** - proven this
session. On a stair step-up the support/swing foot's solve target steps up a full tread in one frame;
its planted toe/leaf then sits inside the riser, so the 025 toe-clearance retry fires, and the retry's
re-solve spikes the joints 40-180 deg. So *every* single-knob attempt trades the clip against the
jank: the retry rate, the constrained-bend-plane continuity, the solve-rate boost, a riser-based
landing, the support-transfer arc, the swing weight ramp and the boundary blend were all tried and
are all null/worse (details and numbers in `AGENT_TASKS/028` and `030`). **Do not re-try them
individually** - a fix must stop the *base pose/target* from producing the clip-worthy step, not
patch the correction. Two more load-bearing facts: the stair swing leg is **released** to the
authored animation (`owner == STAIR_SWING`, `leg["hit"] == false`), so no per-leg target shapes it,
and the predictor's `update_swing_lift` never runs for a no-contact leg. The deeper cause is
architectural: a *flat-ground* walk clip corrected by reactive IK is the wrong base for stairs
(the corrections fight the clip). The two ways out - an authored stair-walk clip, or a procedural
leg gait - are scoped in `AGENT_TASKS/031`; the 030 prototype (a solved swing arc) exists, gated off,
only as a live A/B in the lab.

The completed consolidation is archived at
`AGENT_TASKS/archive/010_foot_ik_target_coordinator_consolidation.md`
(migrating every target owner through one validated boundary); `009` holds the ownership-matrix
review behind that decision, `008` the still-open platform-edge bugs, `011`/`012` newer findings,
`013` the knee-bend-plane search instability (`_select_feasible_bend`, shared by every leg solve
on every surface—three of its own fix attempts and two other pipeline discontinuities before one
finally stuck), `014` an FPS-collapse investigation in `foot_ik_preview.tscn` (performance, not
correctness—closed for the split-safe-root retry cost and a CSG concave-collision fix, but see
its own "Open" section for a separate still-unresolved GPU-side mystery), `015`
an outside architectural assessment (coordinator isn't the actual final authority, implicit
time/coordinate-space contracts, "valid" conflating several distinct states) scoped into
incremental next steps rather than a rewrite, and `007` the earlier stair/locomotion
architecture. Put exact live frames,
coordinates, rejected attempts, and current pass/fail evidence in the relevant numbered task—not
here.

Ownership boundaries:

- `player_foot_ik_modifier.gd`: contact/gait policy and shared-pelvis coordination;
- `foot_ik_ground_sampler.gd`: collision sampling and target/normal smoothing;
- `foot_ik_gait_tracker.gd`: vertical motion, weights, phase, landing, and target locks;
- `foot_ik_stair_predictor.gd`: tread prediction and support transfer;
- `foot_ik_target_coordinator.gd` / `foot_ik_target_plan.gd`: the final arbitration boundary that
  validates a candidate target (stance zone, ground support, reach, toe/leaf envelope) before it
  reaches the solver—not every owner is routed through it yet, see `010`;
- `foot_ik_leg_solver.gd`: closed-form bone output only—no raycasts or support policy.

Foot targets retained across frames must be supported, reachable, on the correct surface, and inside
the rotated body-relative stance rectangle (0.06–0.56 m outward and ±0.40 m longitudinal). Collision
and full weight alone do not prove a valid rendered pose. Check final post-modifier soles, toe/lowest
points, knees, complete skinned leg volume, and intermediate frames.

Preserve authored poses on flat ground. IK should engage for meaningful terrain/contact differences,
not flatten ordinary gait. Unsupported unreachable limbs must return to animation with zero IK; aiming
at any invented point reads as an invisible floor.

Idle freeze, support latches, landing ownership, stair ownership, and locomotion stance locks are
separate state owners. Every release must clear the key used by downstream target locking. When adding
an override, inspect every cache/freeze/lock that can supersede it. A released foot retaining
`_idle_freeze_yaw[side]` is invalid even if the generic trace anomaly summary is clean.

A validated ankle target does not prove a clean pose. Check the toe/leaf's own forward reach (at
the current animated foot orientation) against real geometry too—an ankle plant can be perfectly
supported while the toe pokes into a neighboring riser/platform the ankle-only check never sees.
Verify with a direct `intersect_point` at the toe/leaf's own candidate position, not a raycast
height comparison from above the ankle's column: a downward scan flags any nearby taller surface
as an obstruction even when it is a separate platform with open air beneath it (a legitimate
split-height stance), and never confirms the toe's own point is actually embedded in solid ground.

A fallback plan must never be vetoed by the same check that rejected its primary candidate—that
defeats the fallback's purpose and can drop a leg to full unconstrained animation release instead
of a small, better-than-nothing correction. When migrating a target owner into coordinator
validation, a moving/interpolating target (e.g. an in-flight acquire transition) cannot be
validated the same way as a settled one: checking "is there real ground under this exact
in-flight waypoint" can fail correctly-converging transitions that never touch bad ground;
validate against the real destination instead, or validate once at acquisition start and trust
the interpolation. Migrate and full-suite-verify one owner at a time—two owners together can hide
which one caused a regression, and a single owner can still produce more than one distinct
regression across separate fix attempts.

A correction meant only for a specific recovery case (e.g. pulling a retracted/edge foot back
across the midline) must be scoped to that case, not evaluated unconditionally on every idle
frame—applied too broadly, it fights the authored animation's own ordinary stance/sway on
completely flat ground with no edge or retraction involved. Likewise, a "preserve the authored
pose" fast path must actually take effect whenever its own conditions say so; a separate
mechanism (e.g. pelvis recentering) that forces a full re-solve for unrelated reasons (a pure
lateral shift, not an actual vertical crouch) can silently override it and reintroduce
correction where none was wanted.

Use directional contact clearance: positive means a foot may be above support; negative means the
surface penetrates the foot and must engage IK. Noisy streak counters should decay on marginal noise,
not hard-reset, while genuine swing reversal must reset immediately.

Stairs and ramps have different ownership. Flat discontinuous treads may retain support; continuous
slopes follow current contact. Seamless traversal collision must bypass discrete stair stepping and
clear stale discrete presentation offsets. Keep short-fall movement allowance separate from the
smaller stationary Foot IK support depth.

Anatomical reach is not enough. Preserve side ordering, knee-above-ankle where appropriate, preferred
standing flexion, and a downward shin cone for flat upright idle/walk. Hard joint limits and preferred
standing poses are different constraints. Validate the final rate-limited pose, not only the ideal
two-bone result.

Landing prediction should use last stable grounded foot spacing; airborne poses can narrow before
`jump_land` widens. Validated support must survive brief landing-animation probe misses, but landing
grace and joint-rate continuity still prevent first-frame snaps. Moving landings go directly to the
matching locomotion state rather than translating a static landing pose.

Every newly escaped live Foot IK bug implies a missing regression. Reproduce the exact state or input
sequence and assert the visible symptom across time; final contact/weight checks are insufficient.
When the user's live repro and headless harness disagree, preserve the trace, investigate the call
pattern, and require manual confirmation. A fresh cold spawn at a suspect position/yaw often will
not reproduce a live bug that depends on accumulated state (latches, freezes, transition history);
replay the actual settle-then-move history that led there instead of jumping straight to the
end pose.

A fix that shows zero measurable effect on its target metric is not proof it is wrong. It can be
correct but masked by a separate, larger discontinuity elsewhere in the same pipeline that
dominates the exact measurement being checked—reverting on a null result is still the right
default (see `AGENT_TASKS/013`'s own three-attempt history), but if the null result is
surprising, look for another mechanism hitting the same metric before concluding the approach
itself was wrong. The same fix, unchanged, was confirmed correct once the two other
discontinuities masking it were found and fixed separately.

A shared search/selection function can have more than one independent call site. A fix threaded
through one call site's new parameters (e.g. an added `side`/`delta`) does not reach a different
caller still passing the old, shorter argument list—that caller silently takes whichever
default/early-return branch the new parameters fall back to. Grep every call site of a function
before concluding a fix "does nothing" against a metric; it may simply never execute on the path
that metric exercises.

Hysteresis/rate-limiting is not a universally safe correction to add to a per-frame
recomputation. It helps a value that should track a continuously drifting target (a rotating
body, an ordinary gait swing) but can actively hurt a correction whose entire purpose is to snap
quickly across a hard boundary (e.g. flipping a wrong-side knee back across its sign boundary)—
added lag there can render a visibly wrong intermediate pose for several frames, producing a
worse or differently-located discontinuity than the instant snap it replaced. Do not assume a
smoothing pattern that fixed one call site will help a structurally similar-looking but
functionally different one; verify each on its own terms.

A retry cooldown guarding an expensive per-frame recomputation (e.g. `014`'s ~6500-raycast
split-safe-root ring search) must cover the success path, not only failure. "The cached result is
stale" is often defined as "the caller is already at/satisfied by the last result"—which is
exactly as perpetually true on success as "still hasn't found anything" is on failure. A cooldown
armed only in the failure branch still lets a settled, arrived-at, no-longer-changing state
re-trigger the full expensive search every single frame forever. Confirmed live: this specific gap
was the actual cause of a real 60→35fps drop while idling on angled stairs, after `014`'s own
already-shipped failure-only cooldown had been believed to fully close this class of bug.

When a check's pass/fail is one long chain of `and`-ed conditions, read the exact boolean chain
before assuming which printed field is the blocker. A field that looks like the obvious
candidate (closest in spirit to what changed, or the largest-looking number) can be well under
its own limit while a completely different, unrelated field is the one actually failing.

An idle-pose position/rotation matrix does not need a dense spatial grid: an interior point on a
uniform surface (ramp, flat tread) is translation-invariant, so real bugs cluster at edges,
corners, and heading, not at extra interior samples. Prefer a handful of curated positions
(center plus each edge/corner) crossed with a fine rotation sweep over a full 2D position grid—
`foot_ik_ramp_matrix_check.gd`'s sweep mode cut from 6240 to 168 cases this way with no loss of
found failures (all failures were at edges; none were at center). The same applies to locomotion
coverage: walking only straight along/against a slope's grain and never at a diagonal or
cross-slope heading is a real, easy-to-miss gap—see `AGENT_TASKS/012`.

During Foot IK iteration, run the fast high-signal suite. It includes project checks, core pose and
stair checks, edge landing/safety, landing stability, split stance, idle seams, and planted-idle
stability while excluding the expensive known-red ramp matrices:

```sh
scripts/check_foot_ik_v2.sh
```

Before committing confirmed Foot IK/stair changes, and whenever shared solver or ramp behavior
changes materially, run every exhaustive entrypoint independently and report the complete map even
if one fails early:

```sh
scripts/check.sh
scripts/check_foot_ik.sh
scripts/check_foot_ik_ramp_locomotion.sh
scripts/check_foot_ik_stair_repeat.sh
scripts/check_foot_ik_locomotion.sh
scripts/check_foot_ik_ramps.sh
scripts/check_foot_ik_ramp_sweep.sh
```

Do not parallelize Godot scenes merely to make this suite faster: concurrent imports, shared
`user://` traces, and marker state can contaminate results. Redirect each run to a file and extract
only PASS/FAIL summaries. The multi-character preview is a stress case, not representative one-player
FPS; preserve performance regressions for support searches as well as pose regressions.

`check_foot_ik.sh` is `set -eu` with a hard `exit 1` per failing check (~39 sites), and it is not
run by any active CI workflow (`.github/workflows/project-checks.yml` is manual-trigger-only and
runs `scripts/check.sh` - lint only). This means a pre-existing failure anywhere in its sequence
silently prevents everything after it from ever running locally, including the sibling scripts it
chains at its tail (`check_foot_ik_ramp_locomotion.sh`, `check_foot_ik_stair_repeat.sh`,
`check_foot_ik_locomotion.sh`) and two more it never calls at all
(`check_foot_ik_ramps.sh`, `check_foot_ik_ramp_sweep.sh`) - always run
`scripts/check_foot_ik_all.sh` instead when you need the complete picture (see
[012](AGENT_TASKS/012_foot_ik_ramp_cross_slope_penetration.md)'s "Wired into a runnable
script" section and [015](AGENT_TASKS/015_foot_ik_architecture_direction.md), point 6): it runs
every entrypoint and sibling script in one pass, continuing past failures, and separates
`KNOWN_BASELINE_FAILURES` (edit that list by hand, with a reason, when a baseline genuinely
changes) from new/unexpected ones, which make it exit non-zero. `check_foot_ik.sh` itself stays
fail-fast on purpose for a quick single-issue check; use the `_all` script for anything you plan
to trust before committing.

`check_foot_ik_all.sh` itself used to grade the two ramp-matrix scripts by whole-script label, so
a worse run inside an already-red script could hide forever behind the same `FAIL known` line -
fixed by counting the actual `FOOT_IK_RAMP_CASE FAIL` lines and worst `max_depth_m` directly
instead of trusting `check_foot_ik_ramps.sh`'s own printed `failed_cases=`/`worst_depth_m=`
summary field, which was itself found to be unreliable (reported `0`/`0.0` in a run that actually
had 20 real per-case failures). Verify the harness's own bookkeeping the same way you'd verify
any other code - do not assume a passing/known-failing suite result is trustworthy just because
it has always been treated as the ground truth.

A `SkeletonModifier3D`'s "final pose" accessor is only truly final if it is captured after every
modifier in the chain has run, not just the one that built the cache. `PlayerFootIKModifier`
already computed a complete post-solve snapshot every frame, but `get_visual_bone_global_pose()`
still preferred `PlayerLookPoseModifier`'s own earlier cache unconditionally - correct for bones
only the look modifier ever touches, silently stale for the pelvis, which Foot IK moves
afterward. A new modifier added later in the chain (e.g. a balance/counter-lean layer) makes the
same class of snapshot stale again unless whichever modifier runs last publishes the canonical
one. Frame-stamp any such cache (`Engine.get_physics_frames()`) so a consumer can tell fresh from
stale rather than assuming "was populated at all" is enough.

When snapshotting "what value was already validated/accepted" to compare against later, capture
it inline at the exact site where the real value is selected - do not restate the same
field-priority logic in a second place. A live-tested fix compared a coordinator-validated
target against a re-derived snapshot that read `target` before `ground_target`, while the real
solve-time selection reads `ground_target` first whenever `preserve_idle`/`brace_upper` is true
(a very common idle-stance case) - the mismatch silently invalidated the flag almost always,
making an expensive guard run far more than intended (visible pose change plus a measurable FPS
cost). The fix was to snapshot the actual local variable at its real assignment site, not to
"fix" the restated condition to match; a supposedly-equivalent restatement of selection logic is
exactly where this kind of bug hides.

A brand-new script file's first appearance in a headless test run can produce multiple transient
false failures across unrelated scenes (Godot's script-class import cache still catching up,
observed the moment a `.gd.uid` file first appeared mid-run) - before treating a fresh run's
failures as a real regression from a newly-added file, rerun the full suite once more and rerun
the specific failing scenes individually; if they pass clean the second time, it was the cache,
not the code.

A pelvis/gait quantity gated behind a specific condition (e.g. `is_flat_idle`, `is_edge_asym`)
can read as exactly zero in a case that still looks visually asymmetric to a person watching -
an ordinary split stair stance, both feet individually flat on their own tread but at very
different heights, satisfies `is_flat_idle` and never triggers `_pelvis_lateral_shift`'s
non-zero branch at all. Do not reuse an existing gated signal for a new, differently-scoped
purpose (a cosmetic balance/counter-lean layer, say) without confirming its own gating actually
covers the case the new feature is meant to address; compute an independent signal instead if it
doesn't.

A straight-line `move_toward` between two world-space surface points at different heights (the
idiom this file uses throughout for idle repositioning) only ever checks its two endpoints
against geometry, never the path between them - it can visibly clip through a step's edge/riser
mid-transition even though both endpoints are individually valid, because interpolating X/Y/Z
together takes a shortcut that dips below the higher tread while still short of it horizontally.
A guessed fixed-height lift/arc over the path is not the fix (tried first, still clipped, and
separately needed shrinking once already after it silently ate into an unrelated per-frame joint-
step budget); check the actual swept path against real geometry each frame and hold at the
blocking point instead of pushing through - the character's own continued rotation re-aims next
frame's raw probe, so holding is not a stuck state. This is a different, smaller fix than the
general "deliberate recovery step" feature this project has also discussed; do not conflate them.

`FootClearanceEvaluator.evaluate_box()` (pure box-vs-points geometry, no physics query) is cheap
enough to run every frame for a handful of sample points and is the right tool for asserting "did
this point ever penetrate real geometry during a live replay," not just "is the settled pose
clean" - a repeated-rotation-on-stairs regression check found a real toe/leaf clip this way
(10cm deep, building up over many consecutive frames) that no existing check caught, because
every existing check only measured vertical clearance to whatever's directly below the *settled*
foot. Find the actually-relevant collider(s) generically at runtime (a small-sphere
`intersect_shape` query, then read each hit's `CollisionShape3D`/`BoxShape3D`) rather than
hardcoding tread coordinates, since the point may be near either the surface it's leaving or the
one it's approaching, not the one directly beneath it.

A validated candidate-pose safety check cannot protect a leg that exits earlier through an authored-
pose preservation/release fast path. Treat every pre-solve `continue`/release as a validation bypass:
if the preserved final toe/leaf is measurably inside real geometry, that fast path must yield to the
clearance solve while remaining unchanged for unobstructed flat gait. Confirm the failing frame
actually reaches the intended check before tuning the check itself.

An iterative toe/leaf clearance correction must resample the collider under the new deepest point
after every pitch/target adjustment. On discrete stairs, one correction can move the offender from a
lower tread into its neighboring higher tread; reusing the first hit's surface height makes later
retries identical or lifts against the wrong box. Also structure the loop so the final permitted
correction is evaluated, rather than updating the target once more and then exiting.

Foot IK regressions must pair root transforms and final bone poses from the same physics frame.
`SkeletonModifier3D` may publish after a test node's `_physics_process()`, so a current root plus the
previous frame's `_final_bone_poses` creates false clips at starts, stops, and direction changes. Use
`has_fresh_final_bone_poses()`, sample after modifier publication (often `_process()`), and deduplicate
by `Engine.get_physics_frames()`.

Foot IK's target-coordinator toe/leaf envelope check (`_toe_envelope_valid`,
[archived task 008](AGENT_TASKS/archive/008_foot_ik_platform_edge_safety.md))
only runs for an owner that reaches `_finish_validation` at all - `legacy_transition_active`
(true whenever *either* foot is mid lower-tread transition) silently disables coordinator
validation for every owner except the three lower-transition ones themselves, even for a
completely different, already-settled foot on a totally different owner (e.g. `LANDING_UPPER`)
that isn't transitioning at all. A real live toe-clip investigation initially "fixed" the toe-
envelope check itself (adding a retreat-toward-hip search) and saw zero effect, because the
clipping foot's owner never reached that check in the first place - always confirm which owner
governs the leg's target at the exact failing frame (`get_plan(side).owner`/`.reason`) before
assuming which validation path is responsible; a target can be governed by an entirely different
subsystem than the one being debugged, and two structurally-plausible fixes can both miss for
this reason before the actual gate is found.

Feeding the coordinator's fully-accepted/validated leg target into shared-pelvis centering
(`_apply_support_pelvis_and_legs`'s lateral-shift/reach-drop math) has independently regressed
twice, from two different substitution attempts, for two different reasons - treat this as a
load-bearing boundary, not an oversight to "finish migrating." (1) Pelvis centering can be
`ground_weight`-*weighted* when the two feet's weights differ; the 22cm stance-spacing proposal
adds a *symmetric* +/-11cm offset around the feet's midpoint, and a weighted average of
asymmetrically-weighted, symmetrically-offset points does not equal the original weighted
average - feeding pelvis the post-spacing target caused real body penetration. (2) When the
coordinator's own validation fails, `_raw_recovery_plan` supplies a fallback meant to give the
*leg solve* something reasonable that frame, not to serve as a stable reference; feeding pelvis
that same accepted-plan value inherited its per-frame validation-failure churn and produced a
real pose distortion during ordinary walk locomotion (`AGENT_TASKS/018`, "Shared-pelvis/reach
design"). Both attempts were individually reasoned, individually tested clean against the
existing fixtures, and both still broke something the fixtures didn't cover - use the *stable,
pre-selection* per-leg target for pelvis math, or a value that has deliberately never touched
spacing or the validation-recovery path, not "whatever the leg ultimately solves to."

`leg.get("target", leg.get("ground_target", fallback))` is not a real fallback chain when both
keys are *always* set on every leg every frame - it always resolves to `target`, silently
ignoring any later "prefer `ground_target`" decision made elsewhere (e.g. via a
`prefer_ground_target` flag the coordinator consumes). A `.get(key, fallback)` chain only means
what it looks like when the earlier key's *absence*, not merely a separate boolean elsewhere,
is what should trigger the fallback. This specific gap predates all of today's target-selection
work and was never touched by any of it - grep for the actual precedence flag before assuming
a `.get()` chain already encodes it.

`_gait_tracker.is_body_translating()` is **velocity-based** and reads 0 while the stair controller
moves the root by writing `global_position` (not `velocity`), so it is false during genuine stair
travel. Gating stair logic on it (a preserve-pose escape, a clearance retry) silently never fires
mid-climb. Use the predictor's `is_active()`/`is_descending_treads()`, a position-derived travel
signal, or the animation clip - and verify the gate actually turns on at the failing frame before
concluding the logic is wrong.

A clearance/safety check placed *inside* a `SkeletonModifier3D` pass reads the skeleton **before
that same pass writes its bones**, i.e. the previous pose, not the one it is about to publish
(`_final_bone_poses`). A check there can read "clean" while the harness reads a 1-3cm clip on the
published pose. Measure the pose that will actually be rendered (evaluate the candidate first, or
check after the write) - and remember the published pose is what the regression tests read.

Debug toggles + per-part timing live in `actors/player/foot_ik/foot_ik_debug.gd` (`FootIKDebug`)
and the preview's F6 feature panel ("Debug: subsystem switches + profiler"): one on/off switch per
subsystem (toe clearance, stair support, swing lift, balance, idle stance) plus a profiler that
prints a `[FOOT_IK_PERF]` per-part table. Off by default = zero cost. First measured result: the
`support` (pelvis/support/leg-solve) pipeline is ~78% of the IK frame cost, the clearance retry
~0 - see `AGENT_TASKS/027`. Engine-wide counters remain in `foot_ik_perf_probe.gd` (`FOOT_IK_PERF_LOG=1`).

## Procedural world, plants and planet

**Voxel ground (experiment, branch `voxel-spike`, 2026-11-09):** `planet_lab.tscn -- --voxel` swaps the planet's ground tiles for a voxel terrain (caves, digging), on a CUSTOM
engine only (`E:\Godot\double\srcin`: Godot 4.8 double precision + godot_voxel v1.7 + `native/voxel_planet_module`, installed by `scripts/install_voxel_planet_module.sh`); the stock engine
ignores the flag and the lab runs as before. Read `AGENT_TASKS/096_caves_godot_voxel_spike.md` (the whole log, numbers and dead ends) and `docs/planet_generation.md` (the last section) first;
macOS is `AGENT_TASKS/097`. Nothing the lab preloads may name a voxel class (it must compile on the stock engine).

Code-only worlds: the flat streaming world (`systems/world_gen/`, `AGENT_TASKS/040`), the plants
(`systems/world_gen/flora/`, one `TreeGrower` for every plant but mushrooms, reference
`docs/tree_builder.md`) and a round walkable planet (`systems/planet/`, reference
`docs/planet_generation.md`, handoff `AGENT_TASKS/043`). Durable rules: the planet never changes the
player (it turns the planet under the player, `PlanetFrame`); ground and water are built before plants
and nothing grows in water; do not assign `HeightMapShape3D.map_data` directly (use `set()`, it is a
float64 array in a double precision build); planets above ~1,000 km need the double precision editor
(build notes in the planet doc). The planet follows real causes (orbit, spin and tilt give the sun, day and seasons; do not fake an effect that
has a cause: `AGENT_TASKS/043`). Checks: `species_check.tscn`, `world_lab.tscn -- --world-check`,
`planet_lab.tscn -- --planet-check` and `-- --walk-check --fixed-fps 60`.
Planet generation is an active experiment and changes often: expect to rewrite it, keep no compatibility code for old
approaches, and write new planet computation in native C++ (see "Native first" above).
What we learned (how to measure frames and hitches, where the frame went, clouds, the air, saves,
engine traps): `docs/planet_lessons.md`; read it before changing planet rendering or streaming.

### Measuring planet performance and looking at results

All of it runs through the lab, `godot --path . res://tests/manual/planet/planet_lab.tscn -- <args>`
(every argument is listed in the comment at the top of `tests/manual/planet/planet_lab.gd`; with no
arguments the lab now starts an Earth with a random seed at a tenth of the size (`PLANET_SCALE=1` for the whole
Earth, `--start-menu` for the menu) with the map open first; scripted runs always pass some arguments). Needs a window
(not `--headless`) for anything about frames, shaders or pictures; stop the game after a verification run.
- **Where the time goes:** `PLANET_TIMING=1` prints the laps of making a planet (plates, sea level, climate,
  drainage, river network) and `ground ready after N s, T tiles built`; `--map-first --close-map=N` tests the
  map-first loading. Heavy native calls spread over threads by themselves (above 16 k points), so a run on a
  busy machine is slower than the numbers in docs/planet_generation.md.
- **Frames:** `-- --fps` prints every 300 physics frames: fps (uncapped), draw calls, primitives, tiles and
  the triangles by kind of node (draw calls and primitives are the main pass; shadows are not in them).
  Read the *last* lines: plants and tiles stream in for ~900 frames after the loading screen.
- **What a kind costs:** `--hide=trees|plants|ground|water|grass|full|light` (one kind not drawn),
  `--no-shadow`; the fps difference against a plain run is the cost.
- **Altitude:** `--climb=N` lifts the real player N metres looking down (`--view-alt=N` is a camera
  without a player and does not refresh the tile detail: not for performance).
- **Hitches (streaming):** `--walk-check` and `--fly-check` print `HITCH worst_frame=... frames over 33 ms`
  after the loading; it is noisy (4-38 slow frames between identical runs): run it three times and compare
  the middle values.
- **A person walking round the forest (the real-use performance test):** `-- --plants --grounded --forest-walk=45
  --fixed-fps 60` (add `--run` to jog, `--calm` for no wind). The player walks with the real physics, steers
  round trunks with rays, wanders, unsticks itself, in a gusty wind; after a warm-up it prints `FOREST_WALK`:
  average fps and 1 % low, frame ms p50/p95/p99/worst, slow frames, GPU ms, render CPU ms, draw calls,
  primitives. Counts rendered frames (not physics steps). Run it three times and compare the middle values.
- **Where the GPU time goes (by taking things away):** `scripts/gpu_breakdown.sh [SECONDS]` runs that walk once per
  switched-off thing (trees, ground, plants, water, clouds, sun glow, impostors, bark parallax, bark photos) and
  prints each one's GPU ms and share. One run per line is noisy (about 0.4 ms); never run two at once (one GPU).
  Per-pass GPU times are not readable from scripts: use the editor's Debugger > Visual Profiler.
  (task 101) The custom engine in `E:\Godot\double\src` has a RenderingServer binding for per-pass GPU times
  (`set_frame_profiling_enabled`, `get_frame_profile_areas`), built so far only into the separate
  `godot.windows.editor.double.x86_64.gpuprof.console.exe` (the normal exe needs the same rebuild with the editor closed): the detailed
  perf panel of the HUD then lists the passes with a bar, and `F7` (or `--probe`) in the lab hides and shows each kind (trees by
  distance step ft_a..ft_d, plants, grass, shadows, clouds, shafts...) and prints each one's GPU cost. Standing view only (`--stand`, the player
  frozen); compare numbers inside one run, never across runs (the spot differs: 22-26 ms baselines).
- **Small forest lab (task 101):** `-- --earth --plants --trees --seed=8 --grounded --patch=2000 --forest-walk=20` makes plants and trees only
  2000 m round the spawn (bare ground beyond, no voxel ground): about 20 s to load and a measurement in a minute, against 5-6 minutes for the
  full planet. For anything about far trees (beyond 2 km) use the full planet.
- **More lab switches (task 101):** `--frustum-census` (instances/triangles sent to the GPU against those in view, per size kind),
  `--pop-log` (which tree nodes go in or out of their visibility range while flying), `--fly-test=SPEED,SECONDS --fly-lift=M` (a flight that
  ignores the ground: the same path every run), `--fly-check --fly-height=M`, `--walk-from=N`; `LAB_FADE_OLD=1` brings back the old fade;
  planet-size env switches `PLANET_GRASS_STEP1/2`, `PLANET_PLANT_STEPS`, `PLANET_PLANT_STEP_SCALE`, `PLANET_FAR_THIN`, `PLANET_GRASS_VISIBLE`.
  A video: `--write-movie out.avi --fixed-fps 30 --quit-after N` (ffmpeg turns it into mp4).
- **Runs must not touch the user's settings or focus:** any script that touches the `GraphicsSettings` autoload runs with `PLANET_PRESET=high|medium|...`
  (ephemeral) or it overwrites `settings.cfg`; windowed runs use a temporary `override.cfg` (`[display] window/size/no_focus=true`), `--screen 1`,
  a timeout, and delete it after; one game instance at a time.
- **Pictures:** `-- --shot-frame=N --shot=E:/path/x.png` saves the screen at frame N and quits; read the PNG
  to look at it. Set the scene with `--hour=`, `--year=`, `--weather=rain|snow|storm`, `--view-alt=`,
  `--view-pitch=`, `--radius=`, `--seed=`, `--planet-page`, `--start-menu`. Take one before and one after a
  change at the same arguments.
- **Pass/fail checks** (no window needed): `--planet-check` (also runs `SAVE_CHECK`), `--walk-check`,
  `--swim-check`, `--fly-check` (slow, run in the background), `species_check.tscn`,
  `world_lab.tscn -- --world-check`.
- **Native planet crust (optional C++):** `scripts/setup_native.sh` once per machine builds `native/planet_crust` 
  (godot-cpp and scons are fetched into `~/.cache/godot-native`) and hooks a pull or a checkout to rebuild it
  when the C++ changes; `scripts/build_native.sh` alone builds if needed. Without the library the planet runs
  on the GDScript (the reference, about 5 times slower, no river valleys). `planet_check.sh` checks it
  (`NATIVE_CHECK`). A library must match the engine's precision (the double build has its own, see the
  README of the folder).
- **All checks in one go:** `scripts/planet_check.sh [--quick] [--lint-only]` (lint, import, universe, species, world,
  planet, save, walk, swim and, without `--quick`, fly; one PASS/FAIL line each, exit 1 on a failure; set `GODOT=` if
  `godot` is not on PATH; logs in `$LOG_DIR`).
- Record the numbers in the doc or task you are working on (`planet_lessons.md` has the measured history),
  and keep new measuring tools as lab arguments. A single script that runs everything and compares to a
  budget is planned: `AGENT_TASKS/046`.

### Surface relief from photographs (parallax occlusion, "SPOM")

Real surfaces beat procedural ones: a photographed height map read by the parallax march looks far more
natural than any plate or noise we wrote, and a texture read is cheaper than the procedural height (the
bark change made the forest lab view about 1 ms faster). The recipe, first used for tree bark
(`AGENT_TASKS/084`, findings in `AGENT_TASKS/083_findings.md`), works for anything with a surface:
- **Source:** CC0 maps from Poly Haven (`polyhaven.com`, API `api.polyhaven.com/assets?t=textures`,
  `/files/<name>` for direct links, `/info/<name>` for the real size in mm). Diffuse + displacement at 1k.
  Download to a scratch folder, never commit the downloads, only the packed result.
- **Pack:** one atlas, colour in rgb and the height in alpha, built by a script in `tools/` (see
  `tools/build_bark_atlas.gd`: stretches the height to the full range, lifts dark photos to a real albedo
  of about 0.1 linear luminance). Import it as a Texture2DArray by writing the `.import` with
  `importer="2d_array_texture"` and `slices/horizontal` / `slices/vertical`, then run `godot --headless
  --import`. Sample it as `sampler2DArray ... : source_color`; use `textureLod` inside the march with a
  mip level worked out from the distance (a varying), never derivatives in a loop.
- **Map:** keep the real size of the picture in metres (a table next to the sampler); tile a WHOLE number
  of times round a closed shape so no seam shows; shift each object its own way (a per-object hash) so
  neighbours do not match; gate the march by distance (one step beyond the fade range: every loop needs a
  distance gate, check `--fps` after the change).
- **Use:** the height drives the parallax march, the self shadow, the slope normal and the cavity ambient
  occlusion; the colour is the albedo. Keep a procedural fallback for what has no photo.
- **Where it applies, not yet done:** rocks and cliffs (`AGENT_TASKS/084`), the terrain's scans in
  `planet_ground.gdshader` (it has its own parallax already), buildings and props, ground litter, and
  characters (skin, cloth, leather: needs a UV unwrap that is not stretched; check the seams first).
- **Look at it:** `tests/manual/world/bark_viewer.tscn -- --species=0 --kind=N --dist=1.4 --shot=PATH`;
  compare a render with the photograph side by side before calling it good.

### Procedural surfaces fitted to photographs ("photo-to-procedural", bark first)

A generator copies a real material's look so the image files can go, every tree can differ, and the
look can change with species, age or weather. Built for bark (`AGENT_TASKS/085`, files in `tools/bark/`);
the same pipeline is meant for rock, soil, leaf litter, cliffs and buildings. The loop:
1. **Reference:** Poly Haven CC0 diffuse + displacement, real size from `/info/<name>`. Keep the downloads
   out of the repo (scratch folder).
2. **Measure:** `analyze_flakes.py` cuts the height map into flakes (local threshold + watershed) and reports
   size, aspect, direction, coverage in centimetres. Python is `E:\anaconda3\python.exe` (numpy, scipy,
   cv2, numba, torch + CUDA, `cma`; scikit-image is broken there).
3. **Generator:** `procedural_bark.py` (reference maths, 27 parameters) and `bark_fast.py` (the same in numba,
   20 times faster, identical output). Design it like the real thing (shingled, overlapping flakes with
   ragged edges, grooves, splits), with a few parameters that span the real variety.
4. **Fit:** `bark_perceptual.py`: CMA-ES over the parameters; the loss is the VGG19 Gram matrices of a LIT view of the
   generated height picture (hillshade from two sides + the height; raw heights let the search drift to smooth blobs)
   against the photo's (the look) plus a cheap size term (the Gram matrices do
   not see scale). A statistics-only loss (sizes, spreads) does NOT work: the search finds shapes with
   the right numbers that look wrong. Judge every fit with your own eyes: render generator and photo side
   by side (`gen_vs_photo*.png`) before trusting a loss.
5. **Colour:** `export_fit.py` takes from the photo the mean colour, a ramp by height, how brightness follows
   the cavity and a slow mottling, and writes `systems/world_gen/bark_fits.gd` (generated, never edit).
6. **Game:** `shaders/world/bark_bake.gdshader` is the generator in GLSL (it tiles: every scale a whole number
   of repeats, cell hashes wrapped); `BarkBaker` draws it once into a tile at load (5 to 20 ms a bark) and
   builds the texture array the plant shader samples (`BarkBaker.make_array`, called by
   `PlanetWorld._bake_the_bark`). Bake once and sample: do NOT run the generator inside the parallax march
   (about 30 calls a pixel).
7. **Check:** `bark_viewer.tscn` (F6 in the editor: photographs left, baked procedural right; `--kind=N`,
   `--rise=M` for an angled view, `--species=N`); `--fps` forest view must not get slower; planet_check and
   visual check.
Status: oak (willow) is procedural in the game; pine reads as leaves and ash is too rough with a tile seam,
both stay photographs; maple, palm and cedar have no fit yet. Tool scripts must `quit()` on every path
(a script that errors in `_init` hangs).
Resource limits for the tools: `tools/bark/limits.py` (imported first by the fit scripts) caps the CPU cores
(`BARK_CORES`, default 3 of 6) and lowers the priority; a fit of 10 generations took 24 s at 3 cores. The Godot
runs of the lab use the GPU; no cap there (run one at a time).

Lessons from fitting bark, rock, soil and litter (2026-10-23):
- **Which generator family:** flaky barks (willow/oak) and soft mottled barks (maple) work with the flake generator
  (`procedural_bark.py`, 37 parameters: flakes, swelling + flakes, fibres); leaf litter works with the SAME generator
  turned isotropic (`fit_litter.py`: small cells, flakes turned in any direction); the rock generator (`rock_gen.py`:
  blocks, cracks, strata, rubble) fits rocks numerically but baked it shows a pixel mosaic and a turtle-shell crack
  network, so the game keeps the rock photographs (`PLANET_PROCEDURAL_ROCKS=1` to try). Fibres (cedar) and rings
  (palm) and fine soil speckle still need their own families. Pick the family by LOOKING at the photo first.
- **Loss:** the style loss must see a lit view of the height (hillshade): raw heights drift to smooth blobs. An outlier
  term in the loss made things worse (grey fog).
- **Always** write and look at the side-by-side picture; every statistics-only or number-only success so far looked wrong.
- **Ash:** `fit_ash.py` refits the ash with flakes turned both ways (diagonal criss-cross ridges) into `fits/tree_bark_03_ridges.json`; judged against the photo: still bristling spikes, not criss-cross ridges (the photo is long vertical ridges with cross cuts), so NOT used; the ash stays a photograph. A ridge family was tried (`ridge_gen.py`, long wandering ridges + cross cuts): too clean and blocky (smooth tubes with square cuts), also not used. The photo needs ragged ridge edges and tapered tips; next try: ridges whose edges are broken by the flake generator.
- **Pine (square refit):** `fit_pine.py` (blunt tips, block share up) gives blunter plates but still stacked, overlapping, with black gaps and drip-like lower edges; the photo has flat plates side by side with thin cracks. Kept as `fits/pine_bark_square.json`, not used. Next idea: a plate-tiling (Voronoi-like cells with thin cracks) family instead of overlapping flakes.
- **Pine as plates (best so far):** `plate_gen.py` + `fit_pine_plate.py` (Voronoi plates stretched along the trunk, thin cracks, ragged edges) gives flat plates side by side, the right structure (`fits/pine_bark_plate_vs.png`); a try with more plate height variety (z_var 0.4-1.0, lip up to 0.45) was worse (loss 2.8, black and white plates), so the photo variety is small and the missing depth is at the edges; still too uniform: the photo has deeper steps between plates and more height variety. Not ported to GLSL yet; next: raise plate height variety + a step at overlapping edges, then port to `bark_bake.gdshader` as a kind.
- **Pine plates in the viewer:** `plate_bake.gdshader` + `PlateBaker` + `plate_fits.gd` (`export_plate.py`) bake the plate fit; `bark_viewer` (all fits) shows it in the pine slot. It tiles and has the right crack network; with the per-plate palette (`PALETTE_MIX` 0.85) it now has orange, tan and grey plates like the photo, but an edge shadow (`rim`, 45 %) helps a little; cell size capped at 3-6 cm in `fit_pine_plate.py` (loss 2.09, worse than the 8 cm fit at 1.87, but the picture is closer: plate size matches the photo, another case of best loss != best picture). The baked height is stretched x1.6 around 0.5 for a deeper relief (reads better). The palette matches the photo (mean 0.40,0.33,0.25 both), so the greener look is the shader's lichen paint, not the bake. Remaining difference: relief and plate shape, still lighter than the photo (the photo is browner/orange) so not in the game. Not in the game.
- **Palm (ring family):** `ring_gen.py` + `fit_palm.py`: a thin bright edge line with a slow dark ramp below it, repeated every ring (the profile of the photo), over vertical streaks. Lessons: the photo is 2048 x 1024 px at 0.063 cm/px so the rings are only 11-16 cm apart; the free fit chose 50 cm (global statistics cannot see spacing), so `ring_cm` is capped to 11-16 cm; the loss got worse (2.33) while the picture got right. Now reads as a palm trunk (`fits/palm_tree_bark_ring_vs.png`); ported: `ring_bake.gdshader` + `RingBaker` + `ring_fits.gd` (`export_ring.py`), shown in `bark_viewer` (all fits) in the palm slot: rings tile and read as a palm trunk but too clean (no ring-to-ring variation, scratches or cracks); not in the game.
- **Litter as ground scan maps (groundwork):** `GroundBaker` bakes the litter fit (`LitterFits`, `export_fit.py` from `forest_leaves_03` at 2.3 m, `BarkBaker.bake(name, seed, source)`) and `ground_maps.gdshader` turns the tile into the ground shader's scan maps (colour + occlusion, normal + roughness); `litter_bake_capture.tscn` saves them (200 ms). Compared with the shipped `scans/leaf_c.png` (ambientCG Ground106, which is bare brown dirt, not leaf litter): compared with the real litter photograph (forest_leaves_03) the first bake was far too bright with white blobs (bark colour model, gain 4.9). Now: gain 0.6, mottle 0, palette mix 0.9, darken 0.6 and a refit with base/split/groove blotches capped: leaf hues and tone are close, but the leaves are too thin and small and big dark patches remain (not yet traced; the first suspects are the generator's `base`/`crown` terms). Opt-in in the game: `PLANET_PROCEDURAL_LITTER=1` replaces the `scan_leaf_*` maps with the bake (the shader now takes the scan's mean colour and tile size as uniforms `scan_leaf_mean` and `scan_leaf_size`; the opt-in sets them from the bake. Looked at in the lab at seed 1337: that ground is the red soil, so the leaf scan hardly shows and the two pictures are the same; the litter still needs a view of a dark forest floor). The refit that worked: `cell_cm` 0.8-2.2, `len` 1.0-2.4, `wid` 0.3-0.8, `flake_cover` 1.15-1.25, `base_amp` <= 0.02 (every wider range let the search make huge leaves or huge dark blobs).
- **Checks (2026-10-23):** `planet_check` 21 of 21 pass (its lint step needs `gdlint` on PATH) and `visual_check` passes after the plate, ring, litter and ground-shader changes (all of them viewer-only or opt-in).
- **Leaves:** the plant shader already draws its leaves procedurally (`leaf_cluster`: outline, midrib, side veins, ripple; `frond` for palm and fern leaflets), no leaf photograph is used anywhere in the game, so there is nothing to replace; a photo-fitted leaf (Poly Haven leaf maps) would only be a way to tune those numbers, left for later.
- **Rock face refit (tried):** `fit_rock_face.py` (pits off, rubble forced) gave a lower loss (1.195) but a worse picture: three huge smooth blocks and one black slit, nothing like the photo's pockets of rubble and crevices. The rock generator needs a rubble-pocket term of its own (clusters of small plates inside crevices) rather than range tweaks; rocks stay photographs.
- **Measure the scale first:** `tools/bark/measure_scale.py <folder> <name> <tile m>` prints the correlation length across and along, and the strongest repeat along y of a photographed height map. It found a scale bug: the palm photo is 1024 x 2048 px but the fit took `cm_per_px` from the longer side, so the palm rings were 2x too close (11-16 cm; the photo is 26 cm). `fit_palm.py` now uses tile 2.6 m and rings 20-32 cm and the rendered rings match the photo spacing (loss 1.86 vs 2.33 before). Non-square photos: pass the tile size of the LONG side. Checked all fits: every one is 1024 px square except the cedar (1024 x 2048, tile 1.0 m on the long side, already handled by `tall_slot` and visually matched) and the palm (fixed).
- **Palm photo is squeezed in the atlas:** in `bark_viewer` the photographed palm (left) shows rings about 13 cm apart, the baked ring bark (right, correctly 26 cm) half as dense. The palm photograph is 1024 x 2048 px, squeezed into a square atlas slot like the cedar was, so its rings and scratches are 2x too close in the game (the cedar got `tall_slot`; the palm did not). Fixed for the photograph: `tall_palm` (uniform, 2.0; the viewer sets 1.0 for the baked rings) stretches the palm slot like the cedar's `tall_slot`; the photographed palm now shows its scratches and rings at the right shape in `bark_viewer`. The baked rings are faint in the game (low relief): raise `ring_amp` before using them.
- **Palm rings baked, deeper:** `ring_bake.gdshader` stretches the height x1.8; in `bark_viewer` the rings and streaks read stronger the pixel mosaic came from the finest speckle (cells of 0.3-1 cm, 2-8 px): the speckle is now kept to cells of 1.6 cm or more in `ring_bake.gdshader` and the mosaic is gone. The baked palm is a smooth trunk with soft rings and streaks but lacks the photograph's pits and scratches; the photograph stays. General rule: parallax-mapped bakes need no height detail finer than about 8 px per cell. `planet_check` (22 of 22) and `visual_check` pass with `tall_palm`.
- **Pine plates, speckle floor:** the plate bake keeps its fine speckle to cells of 1.6 cm or more (the same rule as the palm); the plates now read clean with no mosaic, the closest pine so far, still not in the game (relief and plate-edge steps shallower than the photograph).
- **Pine plates, deeper:** edge shadow 0.7 and height x2.0 give clear plate steps; the plates are still softer and rounder than the photograph's craggy ones the lip is now a step (ramp width x0.3, base 0.55): crisper edges, a modest gain; what remains is the photograph's cragginess (plate surfaces are blobby from `tilt` and the soft noise).
- **Opt-in in the game:** `PLANET_PROCEDURAL_PINE=1` and `PLANET_PROCEDURAL_PALM=1` bake the plated pine and the ringed palm into their bark slots (the palm also sets `tall_palm` 1.0); `PLANET_PROCEDURAL_LITTER=1` the litter. Defaults stay the photographs. Cost: the forest walk (30 s, `planet_lab.tscn -- --plants --grounded --forest-walk=30 --fixed-fps 60`) gives GPU 14.3 ms avg with the photographs and 14.6 ms with both opt-ins (fps 51.3 vs 51.7: the same within noise; this machine was also busy).
- **Rock lumps (new family, best rock so far):** `lump_gen.py` + `fit_rock_lump.py` (smooth lumps from a warped low-frequency noise, creased valleys `1-|noise|`, sharp rubble fragments inside the creases, fine grain) on rock_face_04: the picture (`fits/rock_face_04_lump_vs.png`) has the right character (smooth faces, a winding crease carrying rubble) where every blocks-and-cracks fit looked like a polygon map. The loss is HIGH (4.7, the style loss cannot see this either way): judge by the picture. With free ranges the fit made blurry blobs; the creases only came with `crease_depth` 0.4-1, `crease_w` 0.03-0.09, `crease_cm` 22-45, `grain_cm` <= 3. Ported: `lump_bake.gdshader` + `LumpBaker` + `LumpFits` (`export_lump.py`); `lump_bake_capture.tscn` saves the tile; the height matches the Python reference and tiles. Colour model added in the shader (a tone per lump, dark creases, lighter varied rubble, pulled towards the mean 70 %, x0.7 darker): reads as rock with a rubble crack, paler and cleaner than the photograph (dark brown with leaves in the rubble). Next: more creases of different widths, thin secondary cracks, then the rock slots.
- **Opt-in rock lumps:** `PLANET_PROCEDURAL_LUMPS=1` bakes the lump rock face into rock slot 1 (rock_face_04, 2 m tile) in the game and in `rock_viewer.tscn -- --baked`; `PLANET_PROCEDURAL_ROCKS=1` bakes the older blocks-and-cracks fits for the other slots. `rock_viewer` photograph vs lumps: only a few rocks use slot 1 and they look the same at 7 m (a close view is needed to judge).
- **Lumps on the other rock slots: no.** The forced ranges (crease depth 0.4-1, width 0.03-0.09) made all five other rock photographs (boulder, rock_08, rock_06, pitted mossy, dark_rock_02) converge on the SAME winding crease with rubble, which only rock_face_04 has; the others are mottled with no crease (boulder, rock_08), webbed with fine cracks (rock_06) or layered with straight joints (dark_rock_02). Forcing a feature that the photograph lacks is the same cheat as free ranges. `fit_rock_lump.py` is now generic (`<folder> <name> <tile m>`) but each rock needs its own choice of ranges (and probably a second family: mottled boulders = lumps without creases; layered rock = the blocks model with long joints). The five fits were deleted.
- **Plain lumps for mottled boulders (`fit_rock_lump.py ... plain`):** rock_boulder_dry and rock_08 fits (`fits/<name>_lump.json`) give cloudy lumps of the right size and tone range, but a thin dark crease still shows (the crease width range is not low enough to remove it, set `crease_depth` to 0) and the mid-scale cloud detail is smoother than the photographs (the generator has only two lump octaves; add octaves). Not exported or used.
- **Mottled boulders as lumps (works):** a middle noise octave (`mid_cm`, `mid_amp`, two noises, the second turned) in `lump_gen.py` and `lump_bake.gdshader` (15 numbers now), `plain` fits with `crease_depth` 0 for rock_boulder_dry (slot 0) and rock_08 (slot 2), colour crease/rubble only where the height has them. `PLANET_PROCEDURAL_LUMPS=1` bakes slots 0-2 as lumps; `rock_viewer.tscn -- --baked` shows natural mottled stone, with the lighter colour (no x0.7 darkening for faces without a crease) the set is close to the photographed one in tone; the cloud shapes are still larger and the grain softer than the photographs. Slots 3-5 (rock_06 webbed, pitted mossy, dark_rock_02 layered) still photographs.
- **Layered rock (dark_rock_02), blocks model with horizontal strata forced:** `fit_rock_layers.py`: loss 0.82 (the lowest of any rock) but the picture is a few huge blocks with fat black joint bars, worse than the unconstrained fit; deleted. The photograph has horizontal ledges with overhanging lips and small rubble in the joints; a ledge generator (stacked horizontal slabs with an overhang step, like `plate_gen` turned on its side) is the next family to try. Slots 3-5 stay photographs.
- **Ledge family (layered rock, tried):** `ledge_gen.py` + `fit_rock_ledge.py` (stacked horizontal ledges with a sharp lip, vertical joints, rubble in the joints, wavy): it makes the layered structure (`fits/dark_rock_02_ledge_vs.png`) but too regular and mechanical: even bands with a dark and light tone per ledge, none of the photograph's broken, irregular lips and rubble. Unconstrained it gave giant ledges (loss 1.12), constrained to the photograph's 6-14 cm rows it gave busy swooping bands (loss 7.0), with moderate caps (8-22 cm, tilt <= 0.3) the version kept (loss 2.4). Not used; slot 5 stays a photograph.
- **Research (2026-10-23):** `AGENT_TASKS/086_research_texture_fitting_alternatives.md`: MATch/DiffMat (differentiable node graphs), the sliced Wasserstein loss (replaces the Gram loss that keeps rewarding bigger and simpler features) and histogram-preserving randomized tiling (shrinks the atlas). First step planned: a sliced Wasserstein term in `bark_perceptual.py`.
- **Stochastic tiling test:** `PLANET_STOCH_BARK=1` / `bark_viewer --stoch` (see `AGENT_TASKS/086`): +1.1 ms GPU (13.6 to 14.7 ms) in the forest walk; the naive blend breaks the colour (needs the Gaussianised atlas + LUT first).
- **Pine plates with the sliced Wasserstein term (best pine so far):** `SW_WEIGHT=0.5 ZVAR_MAX=0.3 python fit_pine_plate.py ...` (plate tone spread capped, shape from SW) gives tall plates in vertical columns with wavy edges, close to the photograph's layout (`fits/pine_bark_plate_sw2_vs.png`); it replaces `pine_bark_plate.json` and `plate_fits.gd` (the Gram-only fit is in git history). Still opt-in (`PLANET_PROCEDURAL_PINE=1`). Lesson: the SW term needs a cap on the tone parameters, measured from the photograph (its plates are nearly equal in tone).
- **Ash with the sliced Wasserstein term** (`SW_WEIGHT=0.5 ASH_OUT=tree_bark_03_sw.json python fit_ash.py`; `bark_perceptual.fit` now supports `SW_WEIGHT` too): still hanging pointed spikes, like the Gram fit; the photograph is straight parallel ridges with dark grooves. The flake outline itself is the limit (pointed ends), not the loss. Ash stays a photograph; a ridge generator with ragged edges (ridge_gen + noise) remains the idea.
- **Rock face with the sliced Wasserstein term** (`fits/rock_face_04_lump_sw.json`): nearly the same picture as the Gram fit (a wider rubble band along the crease); no gain, so the exported Gram fit stays. The SW term helped only where the Gram fit could not see the SHAPES (pine plates). Rule of thumb: try `SW_WEIGHT=0.5` when the picture has the right tones but the wrong outlines.
- **Layered rock with the SW term:** the ledge fit is the same picture (even bands, regular joints): the generator, not the loss, is the limit. The ledge family needs irregular lips (noise on the step line and broken joints) before any more fitting.
- **Ledge lips and joints roughened** (`rag_cm`, `rag_amp` in `ledge_gen.py`, loss 2.37): the lip lines now wander and the joints slant, but the ledges are still flat even slabs; the photograph is chunky blocks of different heights that overlap in depth. A 3-D look (blocks with their own height and a shadow side) would be needed: the layered rock stays a photograph. Stopping work on slot 5 for now.
- **Baked boards on the cabins (opt-in `PLANET_PROCEDURAL_WOOD=1`, `cabin_viewer.tscn [-- --procedural]`):** the plant shader takes `wood_tile` (WoodBaker, 1.2 m) on the planks material. The walls show clean cut boards with fine grain; the shader's own boards are blotchy with arrow-shaped patches, so the baked ones read better. The roof keeps its red: the mask is the green-to-red ratio of the paint (`smoothstep(0.3, 0.42, g / r)`; the walls are 0.69, the roof 0.40; a difference r - g did not work because the paint is not the raw vertex colour). The dark gable keeps the old blotchy wood. `planet_check` passes 22 of 22 with `PLANET_PROCEDURAL_WOOD=1` set (headless: the bake is skipped there, so this only proves nothing breaks).
- **Red and gravel ground scans (ambientCG Ground111, Ground110; sources in `E:/Temp/claude/refs/ground_sets/`) fitted with `soil_gen.py` (SW 0.3):** the generator cannot do them: gravel is angular chips of all sizes, it makes round pebble dots of one size with thin straight twigs; the red soil has broad horizontal bands, it makes a blotchy cloud with a few dots. Both pictures are far from the photographs, so the scans stay. soil_gen only suits the fine forest earth. Needed: an angular-chip family (the rubble Voronoi in `lump_gen`, plates with random heights and sizes) for gravel, and a banded (strata) family for the red soil.
- **Gravel as angular chips (works, best ground fit so far):** `chip_gen.py` (three size classes of jittered Voronoi chips with a gap, flat tops, tilt, on soft grit) fitted to ambientCG Ground110: `fits/gravel_soil_chips.json`, picture `fits/gravel_soil_chips_vs.png` has the right character (angular chips of mixed sizes on grit) where `soil_gen` gave round dots. Too sparse in the middle size, the large chips too bright, the background too uniform; not baked or ported yet (GLSL port + `ground_maps.gdshader` would turn it into the `scan_gravel_*` maps like the litter).
- **Gravel baked into the ground scan maps (opt-in `PLANET_PROCEDURAL_GRAVEL=1`):** `chip_bake.gdshader` + `ChipBaker` + `ChipFits` (`export_chip.py`), `GroundBaker.bake_gravel()` (also saved by `litter_bake_capture.tscn` as `gravel_c.png`/`gravel_n.png`), and the ground shader now takes `scan_gravel_mean` and `scan_gravel_size` as uniforms like the leaf scan. The baked colour is dark and plain next to the photographed scan (chips a little lighter than the grit, no sand patches or mixed colours); the ground shader divides by the map's mean so only the contrast and the shapes matter. Not looked at in the lab; the photographed scan stays the default.
- **Guide map (task 086):** a 16 x 16 picture of the photograph steering the plates' tones lifts the layout match from 0.07 to 0.56 in Python (`plate_guided.py`); now in the game too: `plate_bake.gdshader` takes `guide[256]` and `guide_mix` (`PlateBaker.GUIDE_MIX` 1.0; 0 = fully procedural), `export_plate.py` writes the guide into `plate_fits.gd` (256 numbers). The baked pine in `bark_viewer` has plates of mixed heights with clear steps, a closer look to the photograph than before. Not compared numerically in the game.
- **Guide map on the lump rocks:** `lump_bake.gdshader` takes `guide[256]`/`guide_mix` (`LumpBaker.GUIDE_MIX` 0.8; 0 = procedural), `export_lump.py` writes it; low-pass correlation of the baked rock_face_04 with the whole photograph 0.63, but that is mostly the one crease; the photograph has a network of straight cracks across the 2 m tile that the generator (one winding crease) does not make, so the whole-tile look is still different. Fits were made on 384 px crops (0.75 m) and miss the large-scale cracks.
- **Rock face with a straight-crack network (works):** a coarse Voronoi edge layer in `lump_gen.py` and `lump_bake.gdshader` (`vor_cm`, `vor_w`, `vor_depth`; 18 numbers now) refitted on the WHOLE 2 m tile (`fit_rock_lump_big.py`, SW 0.3): `fits/rock_face_04_lump_big_vs.png` shows mottled lumps cut by straight cracks with rubble in the older creases: the first rock picture that looks like the photograph as a whole. Lesson: fit on crops only sees crop-scale features; the photograph's main structure (cracks across 1-2 m) lives at the tile scale, so fit at the scale of the object. In the viewer the lump rocks (`PLANET_PROCEDURAL_LUMPS=1`) read as weathered stone with visible grain.
- **Plain-square sheets:** `tools/bark/compare_sheet.py` (see `AGENT_TASKS/086`): photograph and procedural side by side, same size, same lit height, 1:1 crops, feature-size ratios, `fits/sheets/*.png`. Reading the pine sheet corrected my earlier optimism: the plates are uniform tiled blocks with pebbly grain, the photograph is fibrous ridges with deep grooves. Do this check first.
- **Pine plates, deeper grooves and no grain (tried, worse):** forcing `crack_depth` 0.7-1, `fine_amp` <= 0.01, ragged edges (loss 5.0) gave pebbly mush with no plates at all (the warp and rag terms at their minimums tear the cells); reverted to the kept fit. The grooves of the photograph are long and continuous (1-2 cm wide, running along the trunk), which a Voronoi cell edge cannot be: the family itself is wrong for pine; the `ridge`/fibre family (long grooves broken by short cross cracks) with plates inside is the next idea.
- **Sheets for the three barks that ship** (`fits/sheets/bark_willow_02.png`, `trident_maple_bark.png`, `japanese_cedar_bark.png`): feature-size ratios procedural/photo 1.17/1.00, 1.08/1.25, 1.25/0.91, i.e. within about 25 % of the photograph in both directions. The willow (oak slot) height sheet matches the photograph's flake pattern closely: this is the standard the others (pine, ash, palm, rocks) have not reached.
- **Pine as grooved ridges (`fit_pine_ridge.py`, ridge_gen, SW 0.5; sheet `fits/sheets/pine_bark_ridge.png`):** the feature-size ratios are perfect (1.00 / 1.06) and the picture is wrong: smooth wavy tubes with ruled cross-lines, like pipes, where the photograph is jagged, broken ridges with ragged outlines. Lesson: matching feature size does NOT mean matching look; the sheet must be read by eye as well as by the ratios. Fit deleted. Pine needs ridges whose outlines are broken by noise (each ridge cut into plates with ragged ends), i.e. the flake generator with its flakes forced long and narrow, not a clean-line family.
- **Pine as long narrow flakes (best pine so far, `fit_pine_long.py`, SW 0.5, sheet `fits/sheets/pine_bark_long.png`):** the flake generator with `cell_aspect` 2.5-4, `len` 1.2-3, blunt tips, deep grooves: on the plain square it matches the photograph (ratios 1.00 / 1.00; long jagged ridges with ragged outlines, the first pine that does). Baked through `export_fit.py` (kind 2) and `BarkBaker`: the baked height tile has the same structure (checked lit, `baked_pine_bark_height.png`), but in `bark_viewer` the colour paint (per-flake palette mix 0.85) draws big soft blobs over it, so the trunk reads like a plane tree: the PALETTE_MIX for pine should be lower or the palette spatially smaller. The old flake fit is `fits/pine_bark_flakes_old.json`. `PLANET_PROCEDURAL_PINE=1` now bakes this one (the plate version is only in `PlateBaker`, unused).
- **Pine long-flake refit with a size cap (cell 1.4-2.4 cm, aspect 2-3.2, wid <= 1.0) and `PALETTE_MIX` 0.7:** in `bark_viewer` the plates are now the photograph's size with an orange tint; still lighter and shallower. Lesson: the 1/e feature size on the sheet (1.4 cm) measures edge detail, not flake size; the first fit had 8 x 30 cm flakes and a perfect ratio. Cap the flake size from the object view too. Opt-in `PLANET_PROCEDURAL_PINE=1`.
- **Ash as long narrow flakes (`fit_ash_long.py`, SW 0.5, cell 0.35-0.7 cm, aspect 2-3.5; sheet `fits/sheets/tree_bark_03_long.png`, ratios 1.00 / 0.96): the best ash so far: vertical ridges with ragged ends at about the photograph's density; in `bark_viewer` the baked trunk reads as deeply ridged bark (a little rougher and deeper than the photograph, no moss). The old spiky fit is `tree_bark_03_spiky_old.json`. Opt-in `PLANET_PROCEDURAL_ASH=1`. The same recipe (flake generator with flakes forced long and thin, a size cap from the object view, SW 0.5) fixed both pine and ash: try it for every bark that failed.
- **Wood sheet (`fits/sheets/oak_wood_planks.png`):** ratios 0.67 / 0.57 (the grain is too fine by a third and a half); the procedural boards have the same knot-oval pattern repeated every board and razor-straight seams, the photograph has barely visible seams and irregular grain; at game distance the boards read fine in colour, but the height relief is more regular. Fixes: vary the knot pattern per board, soften the seams, grain 1.5x coarser.
- **Wood refit with a coarser grain and fewer knots (`fit_wood2.py`, SW 0.3):** worse: swirly wave grain with big loops (ratio 7.7 across); deleted. The good fit stays. Wood is parked.
- **Palm rings refit with SW 0.5 on the plain square (`fit_palm_long.py`, `fits/palm_sheet.png`):** thin bright ring line with the dark band under it every 26 cm over vertical streaks: the same structure as the photograph; missing the scratches and pits. `RingFits` stays exported with the tile 1.3 m: the game maps a baked tile onto the palm slot's 1.3 m (`BARK_TILE[4]`, `tall_palm` 1.0 for baked rings) and the rings are in centimetres, so their spacing stays right; exporting at 2.6 m would halve it. Opt-in `PLANET_PROCEDURAL_PALM=1`.
- **Litter sheet (`fits/sheets/forest_leaves_03.png`):** the height relief matches the photograph well (crumpled leaves, same density; feature size ratio 1.40 / 1.53, a bit coarse); the baked COLOUR is the weak part: pale tan blobs on dark brown, where the photograph is dark brown with scattered green, olive and orange leaves. The colour model (ramp by height + per-flake palette) makes tan patches; use the photograph's colour clusters with a per-leaf random pick and no height ramp. Height is good enough for the scan's occlusion/normal maps, colour is not.
- **Litter colour measured:** the baked scan colour map has the photograph's mean (0.286, 0.224, 0.132 against 0.271, 0.212, 0.125) but about 30-45 % less contrast (std 0.08 against 0.11); the look "pale tan blobs" is mostly that: the photo has near-black gaps between leaves and a few green leaves. `palette_flat` (bark_bake.gdshader, set for forest_leaves_03) skips the height gating and cavity gain; the colour did not change visibly, so the fault is the three-colour palette (cluster centres smooth the extremes). Fixed in the shader instead (`bark_bake.gdshader`, only with `palette_flat`): each leaf a brightness from 0.45 to 1.55 and the gaps between leaves down to 0.3: the baked std is now 0.115 / 0.098 / 0.059 against the photograph's 0.112 / 0.105 / 0.079 with the mean unchanged (0.283 / 0.223 / 0.131); the sheet shows dark brown with tan leaves, like the photograph minus its green and olive leaves (the palette has no green). Bark bakes are unchanged (the factors are 1 when `palette_flat` is 0).
- **Checks (final of this batch):** `planet_check` 22 of 22 and `visual_check` pass with the current defaults.
- **Scans in the lab (`PLANET_FORCE_SCAN=0|1|2` forces gravel, red or leaf earth everywhere; `planet_lab.tscn -- --seed=1337 --view-alt=0.6 --view-pitch=-70`):** at 0.6 m the photographed and the baked litter/gravel scans are nearly indistinguishable: the ground colour comes from the soil, the fallen-leaf objects and the crumbs lie on top, and the scan only adds relief, occlusion and a little colour variation. So the procedural scans can replace the photographed ones with no visible loss in the game (about 1.1 MB of images each); they stay opt-in until the whole set (red soil too) is procedural. Dune-sand spots (the `--bare --dir=0.45...` views) never show the scans at all.
- **Red gravelly soil (Ground111): the relief is fine crumbled earth with micro pits, the red lumps are COLOUR.** Chips (`chip_gen`) made huge flat plates (wrong); `soil_gen` with twigs and the `crumb` term made a maze (the lattice value noise shows as square corridors); with twigs and crumbs off (`fit_red_soil.py`, SW 0.5) it gives an even rough earth at about 40-50 % of the photograph's feature size, no maze. That is acceptable for a scan's relief; the colour (red lumps on tan) needs its own generator (blobs of red on sand); fit not kept, not exported.
- **Red soil scan baked (opt-in `PLANET_PROCEDURAL_RED=1`):** `soil_bake.gdshader` + `SoilBaker` + `SoilFits` (`export_soil.py`: the fit, the sand and red colours and the red share measured from the photograph) + `GroundBaker.bake_red()`; the ground shader takes `scan_red_mean`/`scan_red_size` like the other two scans. Relative colour contrast of the baked map equals the photographed scan's (0.157 against 0.154); the shapes are red cloud-lumps on fine earth, softer than the real red pebbles. In the lab with `PLANET_FORCE_SCAN=1` the two renders look alike (forcing 0, 1 or 2 all look alike at 0.6 m: the scans add little over the soil colour and the leaf objects). All three ground scans now have a procedural version (gravel, red, leaf).
- **Poly Haven bark catalog (all 15, CC0):** japanese_camphor, japanese_cedar (used), japanese_hackberry, japanese_sycamore, japanese_zelkova, jolcham_oak_bark_01, knotted_pine_bark, metasequoia, palm_bark, palm_tree_bark (used), pine_bark (used), sakura_bark, tree_bark_03 (used), trident_maple (used), bark_willow_02 (used for the oak). There is NO birch. The nearest smooth bark with horizontal marks is `sakura_bark` (cherry, 1.6 m tile): the birch slot could be fitted from it (and recoloured white) instead of the procedural paint. Looked at: smooth bark with short horizontal lenticel dashes (about 2 cm long, every 5-17 cm) and a few long vertical splits; it needs a new "smooth + dashes + splits" generator (no flakes at all), not started.
- **Everything opt-in at once (2026-10-23):** `planet_check` 22 of 22 and `visual_check` pass; forest walk 30 s: all photographs GPU 14.6 ms / 51.3 fps, with PINE+ASH+PALM+LITTER+GRAVEL+RED+WOOD+LUMPS on GPU 14.4 ms / 49.7 fps (the same within noise: baking happens once at load, the shaders sample the same arrays).
- **Birch stand-in from sakura bark (`smooth_gen.py`, `fit_sakura.py`, sheet `fits/sheets/sakura_bark.png`): failed.** First fit (sparse dashes, free): soft vertical bands with a few dashes (loss 6.3, ratios 5.8 / 10.9). Second fit (dense dashes, grain forced): uniform horizontal streaks (loss 14.9, ratio 0.10 along): the photograph's detail is wrapped, overlapping fine layers peeling in short horizontal strips plus long splits with raised lips, an irregular network that dashes on a grid cannot make. Fits deleted; birch keeps its procedural paint. The flake generator turned wide and flat (`fit_sakura_flakes.py`, loss 2.7, ratios 3.3 / 2.2) was also tried: crumpled rock with long vertical veins, nothing like papery horizontal strips. The fourth try, `ledge_gen` turned fine (`fit_sakura_ledge.py`, ledges 0.6-1.6 cm): the right direction (thin horizontal strips) but far too contrasty (loss 13.4) and with none of the vertical splits that structure the photograph; the combination (fine ledges at low contrast + a `smooth_gen` splits layer) was tried too and failed: the fine ledges leave a regular dotted grid (the jitter of `ledge_gen` is too small at 1 cm cells), the splits do not show. Birch/cherry bark is given up for now: the procedural paint stays.
- **Cliffs:** `assets/textures/ground/scans/cliff_*.png` are produced by `scripts/make_cliff_textures.py`, which is entirely procedural (stacked sandstone slabs, no photograph): nothing to replace.
- **Verdict on pine and ash for the default (object view, `bark_viewer --compare --dist=1.2`):** NOT yet. Pine: the procedural trunk is smooth orange-tan blobs; the photograph is dark craggy plates with deep fissures and orange only on the plate faces (lower contrast, no fissures, wrong colour balance). Ash: the procedural ridges are about twice the size of the photograph's and flat-lit, no moss, a sandy yellow where the photograph is grey-green; the plain-square ratios (1.00) hid both. The photographs stay the default for both. To close the gap: pine needs deeper fissures (a darker gap colour and a stronger cavity term in the bake) and the photograph's grey-brown base; ash needs half the cell size (the object view shows what the sheet measured at 1/e could not) and a grey-green ramp.
- **Ash with half the cell size (0.25-0.4 cm), tried:** small rectangular bricks in rows, nothing like the diagonal ridges (worse than the 0.35-0.7 cm fit); reverted. The flake generator cannot make ash's diagonal criss-cross: ash stays on the 0.35-0.7 cm fit as the opt-in and the photograph as the default.
- **Pine depth boost** (`depth_boost` in `bark_bake.gdshader`, `BarkBaker.DEPTH_BOOST` pine 1.0, ash 0.5: stronger cavity shading and darker gaps): in the object view the right-hand pine trunk is still smooth soft blobs against the photograph's craggy plates; the height tile itself has too little relief and the plates too little step, so shading alone cannot add it. The pine stays opt-in. Pine's remaining gap is height structure (the plates need real steps of 3-5x the current height), which means a refit with the height stretched, not a colour fix.
- **Pine height spread x2.2** (`BarkBaker.HEIGHT_SPREAD`): a little more relief on the branches; the trunk in the object view is still big smooth plates with soft edges, not the photograph's craggy detail. Pine parked at "opt-in, close in colour, too smooth in relief".
- **Pitted mossy rock (slot 4) as rounded cells with a crack network (`fit_rock_cells.py`, plate_gen with round cells, SW 0.5):** the right family (cell network with thin cracks): first fit cell ratio 0.96 / 1.00 but elongated cells and fat black cracks (loss 2.0); the tightened fit (stretch <= 1.1, shallow cracks, pits via `fine`) has the pits and rounded cells but cracks still 2x too wide and cells 30 % too small (loss 13). Not kept. Next time: crack width (`crack_w`) capped at 0.02-0.04 and `crack_depth` <= 0.3 with the cell size 12-18 cm, and one more crack level of thin secondary cracks.
- **Pitted mossy rock in the game (opt-in `PLANET_PROCEDURAL_CELLS=1`):** thin-crack refit (cells 12-18 cm, crack_w <= 0.04; sheet `fits/sheets/rock_pitted_mossy.png`, ratios 0.80 / 0.79, loss 6.0): rounded pitted cells separated by cracks, readable as cracked pitted stone though the cracks are still wide step shadows; baked by `PlateBaker` into rock slot 4 (`plate_fits.gd` now has `pine_bark` and `rock_pitted_mossy`). `rock_viewer --baked` renders with no errors; slot 4 rocks are few in that view, so the look is not judged beyond the sheet.
- **Webbed rock_06 (slot 3) as lumps + cracks (`fit_rock_lump_big.py ... rock_06 1.5`, SW 0.3, sheet `fits/sheets/rock_06.png`, ratios 1.21 / 0.76):** smooth lumps with a Voronoi crack network; the photograph is smooth lumps with only 2-3 diagonal cracks and its look comes from colour (black staining on orange), so the relief is plausible but the cracks are too many and polygonal; the colour (flat) is the missing half. Now baked in slot 3 under `PLANET_PROCEDURAL_LUMPS=1` (slots 0-3).
- **Rock staining (`lump_bake.gdshader`: `light_colour`, `dark_colour`, `dark_share`; `export_lump.py` measures them from the photograph, `LumpBaker.STAIN_AMOUNT` per rock):** rock_06 now has orange rock with black stain patches in the hollows, like its photograph (patches blocky and a little pale; the photograph's are ragged and finer). Other lump rocks keep the plain tones (their photographs are dark with LIGHT rubble, not stains: the same code would invert them: rock_face_04 turned half pale).
- **All lump rocks together in `rock_viewer --baked` (LUMPS + CELLS on, slots 0-4):** soft, smooth rocks with grey-brown staining; they read as weathered stone at 6 m but are blurrier than the photographed rocks (less fine grain, no sharp edges). Fine for the opt-in; the photographs stay the default.
- **Layered rock slot 5 as a flat slab with Voronoi cracks (`fit_rock_slab.py`, lump_gen, loss 1.8, ratios 1.00 / 0.92):** huge 40-120 cm polygon cells with white-lipped cracks; the photograph is a flat slab with horizontal seams every 20-40 cm, a few stepped diagonal ledges and a dense net of hairline cracks. The Voronoi crack layer cannot be horizontal-dominant. A stretched Voronoi (aspect 2.5-4) plus a fine hairline Voronoi was tried too (loss 21): still polygons, now with a spider-web of hairlines; reverted (lump_gen.py back to 18 numbers, the shader has p[18]). Slot 5 stays a photograph for good: the photograph's cracks are slab joints (horizontal lines with stepped ledges), which no Voronoi layer makes; a "joint set" generator (random horizontal and vertical lines with offsets) is the only idea left.
- **Pine colour check, plain squares (`pine_col_vs.png`, baked colour vs photograph):** the baked pine is a light tan-pink of overlapping flakes with a few black holes; the photograph is a dark olive-brown network of grooves with orange patches ON the plate faces. Two differences: (1) tone: the bake is about 1.5x lighter and lacks the dark groove network around every plate (cavity shading only darkens the holes, not the flake outlines); (2) the orange sits in random flakes in the bake, on the photograph it follows the plates. Fix needed: an outline-darkening term (distance to the flake edge) in `bark_bake.gdshader`, not more palette tuning. Pine stays opt-in.
- **Pine groove network + darker (done: `edge_dark` and `brightness` in `bark_bake.gdshader`, `BarkBaker.EDGE_DARK`, `BRIGHTNESS`):** `edge_dark` darkens the ground beside every raised flake (4 neighbours 0.7 cm away), `brightness` 0.62 for pine. Baked colour (`pine_col_vs.png`) is now a dark brown with a net of thin dark grooves round the plates, close in tone to the photograph (which has more orange and olive); in the object view (`bark_viewer --compare --kind=2 --dist=1.2`) the right trunk reads as dark craggy pine bark: the closest pine so far. Orange patches are still sparse. `PLANET_PROCEDURAL_PINE=1`.
- **Ash with groove network and darker tone (`EDGE_DARK` 1.0, `BRIGHTNESS` 0.8):** in the object view the right trunk is now dark with strong ridge shadows, closer in tone than the sandy yellow before, but higher contrast and coarser than the photograph's soft grey-green ridges (it reads as dark grey-green stone-like bark). Opt-in `PLANET_PROCEDURAL_ASH=1`; the photograph stays the default.
- **Checks after the pine/ash groove work:** `planet_check` 22 of 22 and `visual_check` pass (headless; the opt-in looks rest on the object-view screenshots).
- **The three shipped barks in the object view (`bark_viewer --compare --dist=1.2`, 2026-10-24):** oak (willow fit) is paler and softer than the photograph (less crisp flake edges); maple is lighter and smoother with less grain; cedar is more orange and coarser than the photograph's fine dark vertical grain. So even the shipped ones are "close at game distance", not equal; the groove-network (`edge_dark`) and `brightness` options that helped pine and ash have not been tried on them (they are defaults: changing them needs a look from the user).
- **Checks after the pine/ash groove work:** `planet_check` 22 of 22 and `visual_check` pass.
- **Grooves tried on the shipped barks (opt-in `PLANET_BARK_GROOVES=1`, `GROOVED_EDGE`/`GROOVED_BRIGHTNESS` in `BarkBaker`; strips of default | grooved for oak, maple, cedar: `gr_vs.png` in the scratch folder):** darker and with more depth; maple gains most (it is no longer a pale smooth cylinder), oak gets crisper edges, cedar a little darker; none is a copy of the photograph. The user should judge them in the lab and say which, if any, becomes the default (`PLANET_BARK_GROOVES=1`).
- **Palm in the object view (2026-10-24, `bark_viewer --compare --kind=5 --dist=1.2`):** the procedural palm shows clear horizontal ring bands on the branch (the photograph has them fainter) and a smooth grey-tan trunk; it lacks the photograph's dark scratches, pits and cracked patches. Reads as a ringed palm trunk; opt-in `PLANET_PROCEDURAL_PALM=1`.
- **Stop hook (2026-10-24):** `.claude/keep_going.sh` + `.claude/settings.local.json` (git-excluded) keep the work going: a Stop hook that blocks the stop while `.claude/keep_going` holds a number > 0 (counts down; `rm` it to stop). Replaces the cron timers.
- **Pine with more orange and broader grooves (`PALETTE_MIX` 0.95, `edge_dark` strength 0.62 with 1.1 cm taps):** in the object view the procedural pine trunk now reads as dark craggy bark with orange-brown plates and soft grooves: the best match so far in colour and depth (still smoother in relief). Opt-in `PLANET_PROCEDURAL_PINE=1`.
- **Checks and timing, 2026-10-24 (after the pine colour and the grooved options):** `planet_check` 22 of 22 and `visual_check` pass; forest walk 30 s: defaults GPU 14.6 ms / 50.9 fps, with every opt-in on (PINE ASH PALM LITTER GRAVEL RED WOOD LUMPS CELLS BARK_GROOVES) GPU 14.7 ms / 49.0 fps: the same within noise.
- **See it yourself (2026-10-24):** `tests/manual/world/square_compare_viewer.tscn` (F6): the photograph and the procedural version of 15 surfaces as two plain squares side by side; Left/Right changes the surface, H switches colour / height lit, G toggles the grooved oak/maple/cedar. And ONE switch for the game: create an empty file `procedural_all` in the project folder (git-excluded) or set `PLANET_PROCEDURAL_ALL=1`, then run the planet world: every opt-in is on (the bark and the ground are baked in `planet_world.gd` only: the nature playground and the other scenes use no baked bark at all). Squares corrected my tree-view judgments: ash was black-and-cream at 2x the photograph's contrast, pine was 1.5x too dark, the grooved oak too dark; now means match (ash 0.53 vs 0.56, pine 0.40 vs 0.40, maple/cedar grooved exact) via `BRIGHTNESS`, `FLATTEN` and `GROOVED_*` in `BarkBaker`.
- **Sharpness (user: "the right square is too blurry"), 2026-10-24:** `crisp` in `bark_bake.gdshader` (a 2-px unsharp mask on the light plus pixel grain, `BarkBaker.CRISP` 1.0 for every bark), `fine_mottle` (1-4 cm colour speckle: maple 0.4, cedar and oak 0.15) and `BRIGHTNESS`/`FLATTEN` for maple and cedar are now in the DEFAULT bake of oak, maple and cedar (a visible change to the shipped barks, judged on `square_compare_viewer`): oak is crisp with sharp flake edges, maple has the photograph's speckle and dark brown tone, cedar is darker and closer but still more orange than the photo. A first version with strength 7 made white blobs; 2.6 is the kept value. Still wrong: ash (bright rectangular streaks, an artefact of its flake lengths), the palm and the rocks were not touched.
- **Zoom and no blur (user, 2026-10-24):** `square_compare_viewer` has a Z key (zoom 1x / 2x / 4x on the same spot of both squares, `--zoom=4`). At 4x the procedural colour was smooth gradients where the photograph has pores, specks and tiny cracks; the bark bake (`crisp`) now adds a 2-px unsharp mask on the light, five octaves of noise from 6 cm down to the pixel, pit and speck layers and per-pixel grain (a first tuning was film-grain noise, a second made camouflage blocks because the noise cells were 2 px; hairline-crack lines looked like contour lines and were removed). Oak at full size is sharp; maple has the right speckle but is still softer than the photograph at 4x; ash refit with blocks capped (`block` <= 0.1, warp forced, cells 0.65-1.0 cm) has no more straight rectangles; the ridges are still vertical and about twice as fine as the photograph's.
- **Palm and gravel colour, 4x zoom (2026-10-24):** palm: the colour now follows the ring (dark under each ring), with grey-tan base, streaks, mottling and tiny lichen specks (it was a flat beige before): reads as the photographed palm at 2x, specks fewer and smaller than the photograph's. Gravel: the earth between the chips is now sandy with grains, patches and dark debris (it was a flat brown); the chips keep a grain; a refit with many chips (`fit_gravel2.py`, loss 8.6) made overlapping flat squares and was reverted (the earlier sparse fit stays; the photograph is mostly small stones, the fit has few). Pine at 4x was already close in the plate colours; leaf litter is blocky (a hard-edged leaf shape): next.
- **Red soil and rock grain (2026-10-24):** `soil_bake.gdshader` has ragged red lumps (finer octaves break the edges), sand grains, dark and pale specks; `lump_bake.gdshader` has five octaves of rock grain, pitting and pale mineral specks. Fine-noise cells smaller than about 3 px become a pixel mosaic at 2-4x zoom: keep fine octaves at 0.5 cm or more. The photograph is still busier (many small red crumbs); the rock photograph has smooth swirls and orange lichen that the grain does not give. Wood boards (wavy ripple pattern, nothing like grain) and leaf litter (too bright, hard-edged) are the two worst squares left.
- **Wood and litter (2026-10-24, zoomed squares):** wood boards: the fitted height is a ripple pattern and was a bad colour source; the colour is now painted as wood (gentle grain lines along the board, pores, a tone per board, crisp fine grain, seams) and reads as oak at 2x (a little stripier than the photograph's cathedral grain; the ripple height is unchanged, so a baked board still bumps like ripples: use a calmer fit for the height next). Leaf litter: darker (leaf tone 0.3-1.05, deep gaps, `BRIGHTNESS` 0.85): dark brown with olive and tan leaves, close to the photograph at 2x; leaf shapes are still blocky next to the photograph's smooth ovals.
- **Rock heights at 1x (lit height view, 2026-10-24):** pine height was already close to the photograph; the lump rocks got fine relief at 1-5 cm (`fr`, 0.045; thresholded pits and finer noise gave square L-shaped marks and were removed) and the straight cracks and the plate cracks were thinned (x0.4, x0.45: the photographs have hairline cracks). Boulder: crisp natural relief now. Left: a dotted loop from the crease layer in the boulder, flat clipped patches where the height saturates, the pitted rock's plates still flat grey.
- **Pitted rock plates (2026-10-24):** the plate bake now adds a dome and 1-6 cm weathering to each plate, and `PlateBaker` widens the stored height range (low end by 50 %, high end by 70 % of the span) because the tops were clipped flat to a constant grey; most plates now show pitted texture like the photograph; a few plates are still flat (their guide height is outside the range): lower the guide mix or widen the range further. `planet_check` 22 of 22 and `visual_check` pass after the rock sharpening.
- **Cedar and ash colour (2026-10-24, 2x squares):** `desaturate` in `bark_bake.gdshader` (`BarkBaker.DESATURATE`: ash 0.2, cedar 0.25, pine 0.1; 0.4-0.5 made the ash silvery) and a lighter `FLATTEN` for cedar (0.45; 0.85 had flattened its grain): cedar is now dark brown with fine vertical grain, matching the photograph's tone; ash is pale olive-gold, a little warmer and shinier than the photograph's beige-grey.
- **Oak, maple, pine tone (2x squares, 2026-10-24):** oak `FLATTEN` 0.4 + `BRIGHTNESS` 0.92 (it had white blobs and black pits; now grey-brown like the photograph), maple `BRIGHTNESS` 0.52, pine `DESATURATE` -0.45 (negative: a saturation boost; the orange plates came back, -0.9 made it yellow). These are the DEFAULT bakes of oak and maple (the shipped barks), so the game looks different: darker and crisper than before.
- **Checks and timing after the squares work (2026-10-24):** `planet_check` 22 of 22 and `visual_check` pass; forest walk: defaults 14.6 ms GPU / 50.5 fps, `PLANET_PROCEDURAL_ALL` 14.4 ms / 49.2 fps. Summary in `AGENT_TASKS/085` round 29.
- **Leaf shapes (2026-10-24):** the litter refit with the ragged-edge term capped (`rag_amp` 0.05-0.08), `len` 0.7-1.15, `wid` 0.5-0.95, `cell_aspect` 1-1.4 and the sliced loss gives smooth leaf-shaped ovals of the photograph's size (the earlier fit made jagged shards, a second made rectangular sticks); on the squares it now reads as leaf litter; leaf directions are random where the photograph's are more aligned, and there are fewer of the large bright olive leaves.
- **Wood cathedral grain (2026-10-24):** two arches per board (`arch` in `wood_bake.gdshader`: a broad hump added to the grain-line coordinate around a random centre) turn the stripes into the photograph's cathedral pattern; the arches are a bit larger and smoother than the photograph's and there are no knots or pale streaks yet. The height is still the fitted ripple pattern.
- **Ash tone (2x squares):** brighter (`BRIGHTNESS` 1.3, `FLATTEN` 0.8) and `DESATURATE` 0.32: pale and close in brightness to the photograph's pale beige-pink; still greener-yellow and with sharper, taller ridges than the photograph's small flat flakes (opt-in `PLANET_PROCEDURAL_ASH`).
- **Pitted rock plates, flat patches fixed (2026-10-24):** `PlateBaker.GUIDE_MIX` 1.0 to 0.55 (the 16x16 guide pushed some plates out of the height range): all plates but one now show pitted texture and the crack network is photograph-like on the lit height square; the cracks are still bright hairlines with a fat black shadow on a few.
- **Wood knots (2026-10-24):** a few small dark oval knots (one candidate per 40 cm cell, about a third of the cells) with faint rings, as in the photograph's occasional small knots; the grain arches are not bent round them yet.
- **Palm lichen drops (2x square):** round white drops from a jittered grid of small discs, denser in patches (like the photograph's clusters); whiter and rounder than the photograph's and a bit regular, which is closer to the photograph than the earlier blocky specks. Opt-in `PLANET_PROCEDURAL_PALM`.
- **Gravel stones (2x square):** the stones are now cool grey, purple-grey and dark (each its own tone) with a soft shaded edge (cavity shading from the height), on the sandy earth: reads as gravel; there are fewer stones than in the photograph (the fit's coverage), and the earth is a little too uniform. Opt-in `PLANET_PROCEDURAL_GRAVEL`.
- **Rock colour on the squares (2026-10-24):** pitted rock: `flat_rock` in `plate_bake.gdshader` paints the plates in the photograph's salmon-orange with soft mottling and only thin dark cracks (the height ramp had made them brown blobs): reads as the photograph's cracked orange rock; rock face and mottled: the white specks were removed (they were dotted noise), they are now soft dark mottled stone; the photographs' fine cracks and chips are not there. Pitted plates show a faint mosaic of 1.2 cm grain cells.
- **Rocks at 4x (2026-10-24):** the lump rocks looked like soft blobs when zoomed; `lump_bake.gdshader` now adds crisp dark flecks and pale quartz flecks from a WARPED noise (the warp breaks the cell-grid alignment that made L-shaped marks) and a per-pixel grain (`fleck_d`, `fleck_p`, `pixel_grain`): sharp small detail at zoom, with a density close to the photographs'; the photographs' larger cracks and colour patches are still missing.
- **Red soil and gravel at 4x (2026-10-24):** both were soft blur when zoomed; they now have crisp flecks from a warped noise plus a per-pixel grain: red soil has grit, pale quartz and many small red crumbs, gravel has grit, a lighter sandy earth and fewer pale specks. Still different: the photograph's red pebbles are larger angular chips and its gravel stones are far denser; the gravel now looks like terrazzo (evenly spread grit).
- **HANDOVER:** `AGENT_TASKS/087_procedural_surfaces_handover.md` explains the whole workflow (square scene, fit, sheet, export, bake, tune, checks), the generator families, the pitfalls and what to do next, so anyone can continue. Checks 2026-10-24 (final of this batch): `planet_check` 22 of 22, `visual_check` pass; forest walk defaults 14.9 ms GPU / 49.3 fps, `PLANET_PROCEDURAL_ALL` 14.8 ms / 47.9 fps.
- **Leaf litter at 4x:** `CRISP` 0.55 for the litter (it was 0): fine grain and sharper leaf edges; the leaves are still more regular and darker than the photograph's, with fewer big pale-green ones.
- **Bark at 4x (maple, oak; 2026-10-24):** `crisp` now also adds angular dark crumbs and pale scales from a warped noise (`crumb_d`, `crumb_p` in `bark_bake.gdshader`): maple at 4x has the photograph's angular flecked grain and its dark brown tone, oak keeps its sharp flake edges. These are the DEFAULT bakes of the shipped barks, so the game's oak, maple and cedar are sharper than before.
- **Wood height (2026-10-24):** the stored height is no longer the fitted ripple: it is derived from the painted grain (dark lines low, seams and pores lower), so the lit-height square now shows fine grain lines like the photograph's (finer and more regular than its coarse rough grain) instead of water ripples. This was the main remaining difference of the wood.
- **Palm height (lit square):** fibre streaks in the height cut to 0.4 and the stretch to 1.1: ring edges with subtle vertical streaks like the photograph's; the photograph also has fine scratches and scrapes the height lacks. Red soil height is a regular bump pattern against the photograph's coarse broken relief; gravel stones sit well on a bumpy earth; litter height is soft.
- **Red soil height (2026-10-24):** the stored height is now a rough crumbly relief from a warped noise (broad lumps of 3-9 cm plus a rough surface) instead of the regular fine bump pattern: close to the photograph's coarse broken relief on the lit square (contrast reduced after the first look). A terraced variant made contour lines and was dropped.
- **Lit height of the shipped barks (2026-10-24):** oak, maple, ash are close to the photographs in character and scale on the lit-height squares; cedar had the right vertical grain with weak contrast: `HEIGHT_SPREAD` cedar 1.6 (the default bake of the shipped cedar changes: deeper relief). The photographs are the standard to keep.
- **Rock heights (lit squares, 2026-10-24):** the Voronoi crack network was a net of straight white polygon lines; it is now thin (width x0.22) and only in places (a coarse mask, depth x0.35): the rock face's cracks are thin like the photograph's. The webbed rock still shows weak polygon-like lines from the fit's own crease terms; the boulder has a dotted loop outline and a couple of flat clipped patches (its crease layer and height range); the mottled rock's fine rough relief matches.
- **Boulder height fixed (2026-10-24):** the dotted loop outline was the rubble layer following a crease the boulder's height does not have (now gated by the crease depth) and the flat grey patches were clipped heights (`LumpBaker` widens the stored height range): clean mottled relief like the photograph's, a little softer. The webbed rock still shows faint polygon lines.
- **Webbed rock height (rock_06):** crack depths cut in the fit (`vor_depth` 0.07, `crease_depth` 0.04, edited in `fits/rock_06_lump.json` and re-exported): a calm smooth rock with faint cracks like the photograph; its two deep diagonal cracks are missing.
- **Pitted rock at 2x (2026-10-24):** the grain-cell mosaic is gone (grain cells 2.4 and 5 cm) and the plates have crisp dark pits, grey lichen patches, small yellow-green flecks and a pixel grain on the salmon stone (`flat_rock` in `plate_bake.gdshader`): the same character as the photograph, sparser; the cracks are still wider and softer than the photograph's thin yellow-edged cracks.
- **Pitted rock cracks thinned (1x square):** cracks x0.22 wide and a thinner rim: a thin crack network like the photograph's with a few thick shadow bands remaining.
- **Ash moss (2026-10-24):** the photograph has green moss and grey lichen on the tile edges; `moss_share`/`moss_colour` in `bark_bake.gdshader` (`BarkBaker.MOSS` ash 0.55) put ragged green bands on both edges (one band across the tile seam on a trunk), partly transparent and with grey lichen flecks: the same layout as the photograph's, smoother and flatter than its fluffy moss. This was the largest remaining difference of the ash. Opt-in `PLANET_PROCEDURAL_ASH`.
- **Fluffy ash moss:** the moss is clumped at three sizes with bright tips, dark gaps and a pixel grain (`clump`, `grain_m`): it reads as moss at 1x on the tile edge. Opt-in `PLANET_PROCEDURAL_ASH`.
- **Red soil colour (2026-10-24):** on the square the sand was grey and the red lumps orange; `soil_bake.gdshader` now tints sand warm tan and red lumps brick red (`mix(vec3(1.04,0.94,0.82), vec3(0.98,0.84,0.78), red)`), with finer dark grit. Judged at 2x zoom on colour only; lit height not rechecked. Opt-in `PLANET_PROCEDURAL_RED`.
- **Wood calmer (2026-10-24):** `wood_bake.gdshader`: arch lift 0.38 to 0.2, line contrast and fine grain lowered (about 40%). Less wavy and less striped on the square; the photograph's grain is finer, with rings bent round knots, which this still lacks. Colour judged at 2x only.
- **Pitted rock cracks (2026-10-24):** `plate_bake.gdshader`: crack width 0.22 to 0.12, lip step 0.55 to 0.8, crack depth x0.8, neighbouring plate heights pulled 45% together. Cracks are thinner on the square; the fat black/white shadow wedges at a few crack ends remain (the photograph has long thin bright cracks and pitted plates).
- **Mottled rock wiggly cracks (2026-10-24):** `wiggle_cracks` uniform in `lump_bake.gdshader` (`LumpBaker.WIGGLE_CRACKS`, rock_08 0.07): the edges of a warped 45 cm Voronoi kept where a slow noise is high, so a few long wiggly cracks appear like the photograph's. Replaces the dropped straight-network try. Slightly more tightly wiggly than the photograph; colour/object view not rechecked.
- **Tried and dropped (2026-10-24):** adding the straight-crack network (`p[16]`, `p[17]`) to the mottled rock gave a polygon net across the square, less like the photograph than none; its cracks are a few long wiggly ones, so they need a warped, sparse crack feature. Mottled rock lit height stays softer than the photograph.
- **Rubble tilt (2026-10-24):** the rubble in the rock face creases was flat-topped Voronoi tiles (a stair-step mosaic in the lit height). `lump_bake.gdshader` now tilts each fragment and bevels its edge, so they read as angular stones. Still busier and more uniform than the photograph's larger broken slabs.
- **Boulder rimmed lobes (2026-10-24):** `rim_lobes` uniform in `lump_bake.gdshader` (set by `LumpBaker.RIM_LOBES`, boulder 0.045, others 0): about a dozen smooth, slightly elongated plates per tile with a raised rim, like the rounded plates of the boulder photograph. Closer on the lit-height square; the photograph's plates are larger, merge into chains and have pits. Opt-in `PLANET_PROCEDURAL_LUMPS`; object view not yet checked.
- **Boulder calm (2026-10-24):** `LumpBaker.CALM` scales the fine and mid relief (fit params 12 and 14) per rock; the boulder keeps 0.5. The change is small on the square (still evenly rough, no rimmed lobes yet): the real fix is a lobe-and-rim feature in `lump_bake.gdshader`.
- **Rock height check (2026-10-24, not changed):** at 2x lit height the boulder is evenly rough all over, while the photograph is smooth with a few sharp lobes, rims and pits (next step: calm the mid octave in `lump_bake.gdshader`, add rimmed lobes). The webbed rock is close apart from the missing deep diagonal cracks (it has a straight-crack network instead).
- **Red soil relief (2026-10-24):** the lit height was twice as contrasty as the photograph with swirls; `soil_bake.gdshader` relief weights lowered (lumpy 0.6 to 0.42, rough 0.14 to 0.1, soil height 0.25 to 0.1). Still swirly at 2x with a few white dots (the pale-speck pits); the photograph is finer and more random.
- **Gravel crumbs (2026-10-24):** the lit height of the gravel square was smooth blobs between hard-edged stones; `chip_bake.gdshader` adds crumbly relief (warped noise at 1 and 2.2 cm, only where there is no stone). Crisper on the square at 2x; still lacks the photograph's fine rubble and twigs. Opt-in `PLANET_PROCEDURAL_GRAVEL`.
- **In the game now:**
- **Guide map on the lump rocks:** `lump_bake.gdshader` takes `guide[256]`/`guide_mix` (`LumpBaker.GUIDE_MIX` 0.8; 0 = procedural), `export_lump.py` writes it; low-pass correlation of the baked rock_face_04 with the whole photograph 0.63, but that is mostly the one crease; the photograph has a network of straight cracks across the 2 m tile that the generator (one winding crease) does not make, so the whole-tile look is still different. Fits were made on 384 px crops (0.75 m) and miss the large-scale cracks.
- **Rock face with a straight-crack network (works):** a coarse Voronoi edge layer in `lump_gen.py` and `lump_bake.gdshader` (`vor_cm`, `vor_w`, `vor_depth`; 18 numbers now) refitted on the WHOLE 2 m tile (`fit_rock_lump_big.py`, SW 0.3): `fits/rock_face_04_lump_big_vs.png` shows mottled lumps cut by straight cracks with rubble in the older creases: the first rock picture that looks like the photograph as a whole. Lesson: fit on crops only sees crop-scale features; the photograph's main structure (cracks across 1-2 m) lives at the tile scale, so fit at the scale of the object. In the viewer the lump rocks (`PLANET_PROCEDURAL_LUMPS=1`) read as weathered stone with visible grain.
- **Plain-square sheets:** `tools/bark/compare_sheet.py` (see `AGENT_TASKS/086`): photograph and procedural side by side, same size, same lit height, 1:1 crops, feature-size ratios, `fits/sheets/*.png`. Reading the pine sheet corrected my earlier optimism: the plates are uniform tiled blocks with pebbly grain, the photograph is fibrous ridges with deep grooves. Do this check first.
- **Pine plates, deeper grooves and no grain (tried, worse):** forcing `crack_depth` 0.7-1, `fine_amp` <= 0.01, ragged edges (loss 5.0) gave pebbly mush with no plates at all (the warp and rag terms at their minimums tear the cells); reverted to the kept fit. The grooves of the photograph are long and continuous (1-2 cm wide, running along the trunk), which a Voronoi cell edge cannot be: the family itself is wrong for pine; the `ridge`/fibre family (long grooves broken by short cross cracks) with plates inside is the next idea.
- **Sheets for the three barks that ship** (`fits/sheets/bark_willow_02.png`, `trident_maple_bark.png`, `japanese_cedar_bark.png`): feature-size ratios procedural/photo 1.17/1.00, 1.08/1.25, 1.25/0.91, i.e. within about 25 % of the photograph in both directions. The willow (oak slot) height sheet matches the photograph's flake pattern closely: this is the standard the others (pine, ash, palm, rocks) have not reached.
- **Pine as grooved ridges (`fit_pine_ridge.py`, ridge_gen, SW 0.5; sheet `fits/sheets/pine_bark_ridge.png`):** the feature-size ratios are perfect (1.00 / 1.06) and the picture is wrong: smooth wavy tubes with ruled cross-lines, like pipes, where the photograph is jagged, broken ridges with ragged outlines. Lesson: matching feature size does NOT mean matching look; the sheet must be read by eye as well as by the ratios. Fit deleted. Pine needs ridges whose outlines are broken by noise (each ridge cut into plates with ragged ends), i.e. the flake generator with its flakes forced long and narrow, not a clean-line family.
- **Pine as long narrow flakes (best pine so far, `fit_pine_long.py`, SW 0.5, sheet `fits/sheets/pine_bark_long.png`):** the flake generator with `cell_aspect` 2.5-4, `len` 1.2-3, blunt tips, deep grooves: on the plain square it matches the photograph (ratios 1.00 / 1.00; long jagged ridges with ragged outlines, the first pine that does). Baked through `export_fit.py` (kind 2) and `BarkBaker`: the baked height tile has the same structure (checked lit, `baked_pine_bark_height.png`), but in `bark_viewer` the colour paint (per-flake palette mix 0.85) draws big soft blobs over it, so the trunk reads like a plane tree: the PALETTE_MIX for pine should be lower or the palette spatially smaller. The old flake fit is `fits/pine_bark_flakes_old.json`. `PLANET_PROCEDURAL_PINE=1` now bakes this one (the plate version is only in `PlateBaker`, unused).
- **Pine long-flake refit with a size cap (cell 1.4-2.4 cm, aspect 2-3.2, wid <= 1.0) and `PALETTE_MIX` 0.7:** in `bark_viewer` the plates are now the photograph's size with an orange tint; still lighter and shallower. Lesson: the 1/e feature size on the sheet (1.4 cm) measures edge detail, not flake size; the first fit had 8 x 30 cm flakes and a perfect ratio. Cap the flake size from the object view too. Opt-in `PLANET_PROCEDURAL_PINE=1`.
- **Ash as long narrow flakes (`fit_ash_long.py`, SW 0.5, cell 0.35-0.7 cm, aspect 2-3.5; sheet `fits/sheets/tree_bark_03_long.png`, ratios 1.00 / 0.96): the best ash so far: vertical ridges with ragged ends at about the photograph's density; in `bark_viewer` the baked trunk reads as deeply ridged bark (a little rougher and deeper than the photograph, no moss). The old spiky fit is `tree_bark_03_spiky_old.json`. Opt-in `PLANET_PROCEDURAL_ASH=1`. The same recipe (flake generator with flakes forced long and thin, a size cap from the object view, SW 0.5) fixed both pine and ash: try it for every bark that failed.
- **Wood sheet (`fits/sheets/oak_wood_planks.png`):** ratios 0.67 / 0.57 (the grain is too fine by a third and a half); the procedural boards have the same knot-oval pattern repeated every board and razor-straight seams, the photograph has barely visible seams and irregular grain; at game distance the boards read fine in colour, but the height relief is more regular. Fixes: vary the knot pattern per board, soften the seams, grain 1.5x coarser.
- **Wood refit with a coarser grain and fewer knots (`fit_wood2.py`, SW 0.3):** worse: swirly wave grain with big loops (ratio 7.7 across); deleted. The good fit stays. Wood is parked.
- **Palm rings refit with SW 0.5 on the plain square (`fit_palm_long.py`, `fits/palm_sheet.png`):** thin bright ring line with the dark band under it every 26 cm over vertical streaks: the same structure as the photograph; missing the scratches and pits. `RingFits` stays exported with the tile 1.3 m: the game maps a baked tile onto the palm slot's 1.3 m (`BARK_TILE[4]`, `tall_palm` 1.0 for baked rings) and the rings are in centimetres, so their spacing stays right; exporting at 2.6 m would halve it. Opt-in `PLANET_PROCEDURAL_PALM=1`.
- **Litter sheet (`fits/sheets/forest_leaves_03.png`):** the height relief matches the photograph well (crumpled leaves, same density; feature size ratio 1.40 / 1.53, a bit coarse); the baked COLOUR is the weak part: pale tan blobs on dark brown, where the photograph is dark brown with scattered green, olive and orange leaves. The colour model (ramp by height + per-flake palette) makes tan patches; use the photograph's colour clusters with a per-leaf random pick and no height ramp. Height is good enough for the scan's occlusion/normal maps, colour is not.
- **Litter colour measured:** the baked scan colour map has the photograph's mean (0.286, 0.224, 0.132 against 0.271, 0.212, 0.125) but about 30-45 % less contrast (std 0.08 against 0.11); the look "pale tan blobs" is mostly that: the photo has near-black gaps between leaves and a few green leaves. `palette_flat` (bark_bake.gdshader, set for forest_leaves_03) skips the height gating and cavity gain; the colour did not change visibly, so the fault is the three-colour palette (cluster centres smooth the extremes). Fixed in the shader instead (`bark_bake.gdshader`, only with `palette_flat`): each leaf a brightness from 0.45 to 1.55 and the gaps between leaves down to 0.3: the baked std is now 0.115 / 0.098 / 0.059 against the photograph's 0.112 / 0.105 / 0.079 with the mean unchanged (0.283 / 0.223 / 0.131); the sheet shows dark brown with tan leaves, like the photograph minus its green and olive leaves (the palette has no green). Bark bakes are unchanged (the factors are 1 when `palette_flat` is 0).
- **Checks (final of this batch):** `planet_check` 22 of 22 and `visual_check` pass with the current defaults.
- **Scans in the lab (`PLANET_FORCE_SCAN=0|1|2` forces gravel, red or leaf earth everywhere; `planet_lab.tscn -- --seed=1337 --view-alt=0.6 --view-pitch=-70`):** at 0.6 m the photographed and the baked litter/gravel scans are nearly indistinguishable: the ground colour comes from the soil, the fallen-leaf objects and the crumbs lie on top, and the scan only adds relief, occlusion and a little colour variation. So the procedural scans can replace the photographed ones with no visible loss in the game (about 1.1 MB of images each); they stay opt-in until the whole set (red soil too) is procedural. Dune-sand spots (the `--bare --dir=0.45...` views) never show the scans at all.
- **Red gravelly soil (Ground111): the relief is fine crumbled earth with micro pits, the red lumps are COLOUR.** Chips (`chip_gen`) made huge flat plates (wrong); `soil_gen` with twigs and the `crumb` term made a maze (the lattice value noise shows as square corridors); with twigs and crumbs off (`fit_red_soil.py`, SW 0.5) it gives an even rough earth at about 40-50 % of the photograph's feature size, no maze. That is acceptable for a scan's relief; the colour (red lumps on tan) needs its own generator (blobs of red on sand); fit not kept, not exported.
- **Red soil scan baked (opt-in `PLANET_PROCEDURAL_RED=1`):** `soil_bake.gdshader` + `SoilBaker` + `SoilFits` (`export_soil.py`: the fit, the sand and red colours and the red share measured from the photograph) + `GroundBaker.bake_red()`; the ground shader takes `scan_red_mean`/`scan_red_size` like the other two scans. Relative colour contrast of the baked map equals the photographed scan's (0.157 against 0.154); the shapes are red cloud-lumps on fine earth, softer than the real red pebbles. In the lab with `PLANET_FORCE_SCAN=1` the two renders look alike (forcing 0, 1 or 2 all look alike at 0.6 m: the scans add little over the soil colour and the leaf objects). All three ground scans now have a procedural version (gravel, red, leaf).
- **Poly Haven bark catalog (all 15, CC0):** japanese_camphor, japanese_cedar (used), japanese_hackberry, japanese_sycamore, japanese_zelkova, jolcham_oak_bark_01, knotted_pine_bark, metasequoia, palm_bark, palm_tree_bark (used), pine_bark (used), sakura_bark, tree_bark_03 (used), trident_maple (used), bark_willow_02 (used for the oak). There is NO birch. The nearest smooth bark with horizontal marks is `sakura_bark` (cherry, 1.6 m tile): the birch slot could be fitted from it (and recoloured white) instead of the procedural paint. Looked at: smooth bark with short horizontal lenticel dashes (about 2 cm long, every 5-17 cm) and a few long vertical splits; it needs a new "smooth + dashes + splits" generator (no flakes at all), not started.
- **Everything opt-in at once (2026-10-23):** `planet_check` 22 of 22 and `visual_check` pass; forest walk 30 s: all photographs GPU 14.6 ms / 51.3 fps, with PINE+ASH+PALM+LITTER+GRAVEL+RED+WOOD+LUMPS on GPU 14.4 ms / 49.7 fps (the same within noise: baking happens once at load, the shaders sample the same arrays).
- **Birch stand-in from sakura bark (`smooth_gen.py`, `fit_sakura.py`, sheet `fits/sheets/sakura_bark.png`): failed.** First fit (sparse dashes, free): soft vertical bands with a few dashes (loss 6.3, ratios 5.8 / 10.9). Second fit (dense dashes, grain forced): uniform horizontal streaks (loss 14.9, ratio 0.10 along): the photograph's detail is wrapped, overlapping fine layers peeling in short horizontal strips plus long splits with raised lips, an irregular network that dashes on a grid cannot make. Fits deleted; birch keeps its procedural paint. The flake generator turned wide and flat (`fit_sakura_flakes.py`, loss 2.7, ratios 3.3 / 2.2) was also tried: crumpled rock with long vertical veins, nothing like papery horizontal strips. The fourth try, `ledge_gen` turned fine (`fit_sakura_ledge.py`, ledges 0.6-1.6 cm): the right direction (thin horizontal strips) but far too contrasty (loss 13.4) and with none of the vertical splits that structure the photograph; the combination (fine ledges at low contrast + a `smooth_gen` splits layer) was tried too and failed: the fine ledges leave a regular dotted grid (the jitter of `ledge_gen` is too small at 1 cm cells), the splits do not show. Birch/cherry bark is given up for now: the procedural paint stays.
- **Cliffs:** `assets/textures/ground/scans/cliff_*.png` are produced by `scripts/make_cliff_textures.py`, which is entirely procedural (stacked sandstone slabs, no photograph): nothing to replace.
- **Verdict on pine and ash for the default (object view, `bark_viewer --compare --dist=1.2`):** NOT yet. Pine: the procedural trunk is smooth orange-tan blobs; the photograph is dark craggy plates with deep fissures and orange only on the plate faces (lower contrast, no fissures, wrong colour balance). Ash: the procedural ridges are about twice the size of the photograph's and flat-lit, no moss, a sandy yellow where the photograph is grey-green; the plain-square ratios (1.00) hid both. The photographs stay the default for both. To close the gap: pine needs deeper fissures (a darker gap colour and a stronger cavity term in the bake) and the photograph's grey-brown base; ash needs half the cell size (the object view shows what the sheet measured at 1/e could not) and a grey-green ramp.
- **Ash with half the cell size (0.25-0.4 cm), tried:** small rectangular bricks in rows, nothing like the diagonal ridges (worse than the 0.35-0.7 cm fit); reverted. The flake generator cannot make ash's diagonal criss-cross: ash stays on the 0.35-0.7 cm fit as the opt-in and the photograph as the default.
- **Pine depth boost** (`depth_boost` in `bark_bake.gdshader`, `BarkBaker.DEPTH_BOOST` pine 1.0, ash 0.5: stronger cavity shading and darker gaps): in the object view the right-hand pine trunk is still smooth soft blobs against the photograph's craggy plates; the height tile itself has too little relief and the plates too little step, so shading alone cannot add it. The pine stays opt-in. Pine's remaining gap is height structure (the plates need real steps of 3-5x the current height), which means a refit with the height stretched, not a colour fix.
- **Pine height spread x2.2** (`BarkBaker.HEIGHT_SPREAD`): a little more relief on the branches; the trunk in the object view is still big smooth plates with soft edges, not the photograph's craggy detail. Pine parked at "opt-in, close in colour, too smooth in relief".
- **Pitted mossy rock (slot 4) as rounded cells with a crack network (`fit_rock_cells.py`, plate_gen with round cells, SW 0.5):** the right family (cell network with thin cracks): first fit cell ratio 0.96 / 1.00 but elongated cells and fat black cracks (loss 2.0); the tightened fit (stretch <= 1.1, shallow cracks, pits via `fine`) has the pits and rounded cells but cracks still 2x too wide and cells 30 % too small (loss 13). Not kept. Next time: crack width (`crack_w`) capped at 0.02-0.04 and `crack_depth` <= 0.3 with the cell size 12-18 cm, and one more crack level of thin secondary cracks.
- **Pitted mossy rock in the game (opt-in `PLANET_PROCEDURAL_CELLS=1`):** thin-crack refit (cells 12-18 cm, crack_w <= 0.04; sheet `fits/sheets/rock_pitted_mossy.png`, ratios 0.80 / 0.79, loss 6.0): rounded pitted cells separated by cracks, readable as cracked pitted stone though the cracks are still wide step shadows; baked by `PlateBaker` into rock slot 4 (`plate_fits.gd` now has `pine_bark` and `rock_pitted_mossy`). `rock_viewer --baked` renders with no errors; slot 4 rocks are few in that view, so the look is not judged beyond the sheet.
- **Webbed rock_06 (slot 3) as lumps + cracks (`fit_rock_lump_big.py ... rock_06 1.5`, SW 0.3, sheet `fits/sheets/rock_06.png`, ratios 1.21 / 0.76):** smooth lumps with a Voronoi crack network; the photograph is smooth lumps with only 2-3 diagonal cracks and its look comes from colour (black staining on orange), so the relief is plausible but the cracks are too many and polygonal; the colour (flat) is the missing half. Now baked in slot 3 under `PLANET_PROCEDURAL_LUMPS=1` (slots 0-3).
- **Rock staining (`lump_bake.gdshader`: `light_colour`, `dark_colour`, `dark_share`; `export_lump.py` measures them from the photograph, `LumpBaker.STAIN_AMOUNT` per rock):** rock_06 now has orange rock with black stain patches in the hollows, like its photograph (patches blocky and a little pale; the photograph's are ragged and finer). Other lump rocks keep the plain tones (their photographs are dark with LIGHT rubble, not stains: the same code would invert them: rock_face_04 turned half pale).
- **All lump rocks together in `rock_viewer --baked` (LUMPS + CELLS on, slots 0-4):** soft, smooth rocks with grey-brown staining; they read as weathered stone at 6 m but are blurrier than the photographed rocks (less fine grain, no sharp edges). Fine for the opt-in; the photographs stay the default.
- **Layered rock slot 5 as a flat slab with Voronoi cracks (`fit_rock_slab.py`, lump_gen, loss 1.8, ratios 1.00 / 0.92):** huge 40-120 cm polygon cells with white-lipped cracks; the photograph is a flat slab with horizontal seams every 20-40 cm, a few stepped diagonal ledges and a dense net of hairline cracks. The Voronoi crack layer cannot be horizontal-dominant. A stretched Voronoi (aspect 2.5-4) plus a fine hairline Voronoi was tried too (loss 21): still polygons, now with a spider-web of hairlines; reverted (lump_gen.py back to 18 numbers, the shader has p[18]). Slot 5 stays a photograph for good: the photograph's cracks are slab joints (horizontal lines with stepped ledges), which no Voronoi layer makes; a "joint set" generator (random horizontal and vertical lines with offsets) is the only idea left.
- **Pine colour check, plain squares (`pine_col_vs.png`, baked colour vs photograph):** the baked pine is a light tan-pink of overlapping flakes with a few black holes; the photograph is a dark olive-brown network of grooves with orange patches ON the plate faces. Two differences: (1) tone: the bake is about 1.5x lighter and lacks the dark groove network around every plate (cavity shading only darkens the holes, not the flake outlines); (2) the orange sits in random flakes in the bake, on the photograph it follows the plates. Fix needed: an outline-darkening term (distance to the flake edge) in `bark_bake.gdshader`, not more palette tuning. Pine stays opt-in.
- **Pine groove network + darker (done: `edge_dark` and `brightness` in `bark_bake.gdshader`, `BarkBaker.EDGE_DARK`, `BRIGHTNESS`):** `edge_dark` darkens the ground beside every raised flake (4 neighbours 0.7 cm away), `brightness` 0.62 for pine. Baked colour (`pine_col_vs.png`) is now a dark brown with a net of thin dark grooves round the plates, close in tone to the photograph (which has more orange and olive); in the object view (`bark_viewer --compare --kind=2 --dist=1.2`) the right trunk reads as dark craggy pine bark: the closest pine so far. Orange patches are still sparse. `PLANET_PROCEDURAL_PINE=1`.
- **Ash with groove network and darker tone (`EDGE_DARK` 1.0, `BRIGHTNESS` 0.8):** in the object view the right trunk is now dark with strong ridge shadows, closer in tone than the sandy yellow before, but higher contrast and coarser than the photograph's soft grey-green ridges (it reads as dark grey-green stone-like bark). Opt-in `PLANET_PROCEDURAL_ASH=1`; the photograph stays the default.
- **Checks after the pine/ash groove work:** `planet_check` 22 of 22 and `visual_check` pass (headless; the opt-in looks rest on the object-view screenshots).
- **The three shipped barks in the object view (`bark_viewer --compare --dist=1.2`, 2026-10-24):** oak (willow fit) is paler and softer than the photograph (less crisp flake edges); maple is lighter and smoother with less grain; cedar is more orange and coarser than the photograph's fine dark vertical grain. So even the shipped ones are "close at game distance", not equal; the groove-network (`edge_dark`) and `brightness` options that helped pine and ash have not been tried on them (they are defaults: changing them needs a look from the user).
- **Checks after the pine/ash groove work:** `planet_check` 22 of 22 and `visual_check` pass.
- **Grooves tried on the shipped barks (opt-in `PLANET_BARK_GROOVES=1`, `GROOVED_EDGE`/`GROOVED_BRIGHTNESS` in `BarkBaker`; strips of default | grooved for oak, maple, cedar: `gr_vs.png` in the scratch folder):** darker and with more depth; maple gains most (it is no longer a pale smooth cylinder), oak gets crisper edges, cedar a little darker; none is a copy of the photograph. The user should judge them in the lab and say which, if any, becomes the default (`PLANET_BARK_GROOVES=1`).
- **Palm in the object view (2026-10-24, `bark_viewer --compare --kind=5 --dist=1.2`):** the procedural palm shows clear horizontal ring bands on the branch (the photograph has them fainter) and a smooth grey-tan trunk; it lacks the photograph's dark scratches, pits and cracked patches. Reads as a ringed palm trunk; opt-in `PLANET_PROCEDURAL_PALM=1`.
- **Stop hook (2026-10-24):** `.claude/keep_going.sh` + `.claude/settings.local.json` (git-excluded) keep the work going: a Stop hook that blocks the stop while `.claude/keep_going` holds a number > 0 (counts down; `rm` it to stop). Replaces the cron timers.
- **Pine with more orange and broader grooves (`PALETTE_MIX` 0.95, `edge_dark` strength 0.62 with 1.1 cm taps):** in the object view the procedural pine trunk now reads as dark craggy bark with orange-brown plates and soft grooves: the best match so far in colour and depth (still smoother in relief). Opt-in `PLANET_PROCEDURAL_PINE=1`.
- **Checks and timing, 2026-10-24 (after the pine colour and the grooved options):** `planet_check` 22 of 22 and `visual_check` pass; forest walk 30 s: defaults GPU 14.6 ms / 50.9 fps, with every opt-in on (PINE ASH PALM LITTER GRAVEL RED WOOD LUMPS CELLS BARK_GROOVES) GPU 14.7 ms / 49.0 fps: the same within noise.
- **See it yourself (2026-10-24):** `tests/manual/world/square_compare_viewer.tscn` (F6): the photograph and the procedural version of 15 surfaces as two plain squares side by side; Left/Right changes the surface, H switches colour / height lit, G toggles the grooved oak/maple/cedar. And ONE switch for the game: create an empty file `procedural_all` in the project folder (git-excluded) or set `PLANET_PROCEDURAL_ALL=1`, then run the planet world: every opt-in is on (the bark and the ground are baked in `planet_world.gd` only: the nature playground and the other scenes use no baked bark at all). Squares corrected my tree-view judgments: ash was black-and-cream at 2x the photograph's contrast, pine was 1.5x too dark, the grooved oak too dark; now means match (ash 0.53 vs 0.56, pine 0.40 vs 0.40, maple/cedar grooved exact) via `BRIGHTNESS`, `FLATTEN` and `GROOVED_*` in `BarkBaker`.
- **Sharpness (user: "the right square is too blurry"), 2026-10-24:** `crisp` in `bark_bake.gdshader` (a 2-px unsharp mask on the light plus pixel grain, `BarkBaker.CRISP` 1.0 for every bark), `fine_mottle` (1-4 cm colour speckle: maple 0.4, cedar and oak 0.15) and `BRIGHTNESS`/`FLATTEN` for maple and cedar are now in the DEFAULT bake of oak, maple and cedar (a visible change to the shipped barks, judged on `square_compare_viewer`): oak is crisp with sharp flake edges, maple has the photograph's speckle and dark brown tone, cedar is darker and closer but still more orange than the photo. A first version with strength 7 made white blobs; 2.6 is the kept value. Still wrong: ash (bright rectangular streaks, an artefact of its flake lengths), the palm and the rocks were not touched.
- **Zoom and no blur (user, 2026-10-24):** `square_compare_viewer` has a Z key (zoom 1x / 2x / 4x on the same spot of both squares, `--zoom=4`). At 4x the procedural colour was smooth gradients where the photograph has pores, specks and tiny cracks; the bark bake (`crisp`) now adds a 2-px unsharp mask on the light, five octaves of noise from 6 cm down to the pixel, pit and speck layers and per-pixel grain (a first tuning was film-grain noise, a second made camouflage blocks because the noise cells were 2 px; hairline-crack lines looked like contour lines and were removed). Oak at full size is sharp; maple has the right speckle but is still softer than the photograph at 4x; ash refit with blocks capped (`block` <= 0.1, warp forced, cells 0.65-1.0 cm) has no more straight rectangles; the ridges are still vertical and about twice as fine as the photograph's.
- **Palm and gravel colour, 4x zoom (2026-10-24):** palm: the colour now follows the ring (dark under each ring), with grey-tan base, streaks, mottling and tiny lichen specks (it was a flat beige before): reads as the photographed palm at 2x, specks fewer and smaller than the photograph's. Gravel: the earth between the chips is now sandy with grains, patches and dark debris (it was a flat brown); the chips keep a grain; a refit with many chips (`fit_gravel2.py`, loss 8.6) made overlapping flat squares and was reverted (the earlier sparse fit stays; the photograph is mostly small stones, the fit has few). Pine at 4x was already close in the plate colours; leaf litter is blocky (a hard-edged leaf shape): next.
- **Red soil and rock grain (2026-10-24):** `soil_bake.gdshader` has ragged red lumps (finer octaves break the edges), sand grains, dark and pale specks; `lump_bake.gdshader` has five octaves of rock grain, pitting and pale mineral specks. Fine-noise cells smaller than about 3 px become a pixel mosaic at 2-4x zoom: keep fine octaves at 0.5 cm or more. The photograph is still busier (many small red crumbs); the rock photograph has smooth swirls and orange lichen that the grain does not give. Wood boards (wavy ripple pattern, nothing like grain) and leaf litter (too bright, hard-edged) are the two worst squares left.
- **Wood and litter (2026-10-24, zoomed squares):** wood boards: the fitted height is a ripple pattern and was a bad colour source; the colour is now painted as wood (gentle grain lines along the board, pores, a tone per board, crisp fine grain, seams) and reads as oak at 2x (a little stripier than the photograph's cathedral grain; the ripple height is unchanged, so a baked board still bumps like ripples: use a calmer fit for the height next). Leaf litter: darker (leaf tone 0.3-1.05, deep gaps, `BRIGHTNESS` 0.85): dark brown with olive and tan leaves, close to the photograph at 2x; leaf shapes are still blocky next to the photograph's smooth ovals.
- **Rock heights at 1x (lit height view, 2026-10-24):** pine height was already close to the photograph; the lump rocks got fine relief at 1-5 cm (`fr`, 0.045; thresholded pits and finer noise gave square L-shaped marks and were removed) and the straight cracks and the plate cracks were thinned (x0.4, x0.45: the photographs have hairline cracks). Boulder: crisp natural relief now. Left: a dotted loop from the crease layer in the boulder, flat clipped patches where the height saturates, the pitted rock's plates still flat grey.
- **Pitted rock plates (2026-10-24):** the plate bake now adds a dome and 1-6 cm weathering to each plate, and `PlateBaker` widens the stored height range (low end by 50 %, high end by 70 % of the span) because the tops were clipped flat to a constant grey; most plates now show pitted texture like the photograph; a few plates are still flat (their guide height is outside the range): lower the guide mix or widen the range further. `planet_check` 22 of 22 and `visual_check` pass after the rock sharpening.
- **Cedar and ash colour (2026-10-24, 2x squares):** `desaturate` in `bark_bake.gdshader` (`BarkBaker.DESATURATE`: ash 0.2, cedar 0.25, pine 0.1; 0.4-0.5 made the ash silvery) and a lighter `FLATTEN` for cedar (0.45; 0.85 had flattened its grain): cedar is now dark brown with fine vertical grain, matching the photograph's tone; ash is pale olive-gold, a little warmer and shinier than the photograph's beige-grey.
- **Oak, maple, pine tone (2x squares, 2026-10-24):** oak `FLATTEN` 0.4 + `BRIGHTNESS` 0.92 (it had white blobs and black pits; now grey-brown like the photograph), maple `BRIGHTNESS` 0.52, pine `DESATURATE` -0.45 (negative: a saturation boost; the orange plates came back, -0.9 made it yellow). These are the DEFAULT bakes of oak and maple (the shipped barks), so the game looks different: darker and crisper than before.
- **Checks and timing after the squares work (2026-10-24):** `planet_check` 22 of 22 and `visual_check` pass; forest walk: defaults 14.6 ms GPU / 50.5 fps, `PLANET_PROCEDURAL_ALL` 14.4 ms / 49.2 fps. Summary in `AGENT_TASKS/085` round 29.
- **Leaf shapes (2026-10-24):** the litter refit with the ragged-edge term capped (`rag_amp` 0.05-0.08), `len` 0.7-1.15, `wid` 0.5-0.95, `cell_aspect` 1-1.4 and the sliced loss gives smooth leaf-shaped ovals of the photograph's size (the earlier fit made jagged shards, a second made rectangular sticks); on the squares it now reads as leaf litter; leaf directions are random where the photograph's are more aligned, and there are fewer of the large bright olive leaves.
- **Wood cathedral grain (2026-10-24):** two arches per board (`arch` in `wood_bake.gdshader`: a broad hump added to the grain-line coordinate around a random centre) turn the stripes into the photograph's cathedral pattern; the arches are a bit larger and smoother than the photograph's and there are no knots or pale streaks yet. The height is still the fitted ripple pattern.
- **Ash tone (2x squares):** brighter (`BRIGHTNESS` 1.3, `FLATTEN` 0.8) and `DESATURATE` 0.32: pale and close in brightness to the photograph's pale beige-pink; still greener-yellow and with sharper, taller ridges than the photograph's small flat flakes (opt-in `PLANET_PROCEDURAL_ASH`).
- **Pitted rock plates, flat patches fixed (2026-10-24):** `PlateBaker.GUIDE_MIX` 1.0 to 0.55 (the 16x16 guide pushed some plates out of the height range): all plates but one now show pitted texture and the crack network is photograph-like on the lit height square; the cracks are still bright hairlines with a fat black shadow on a few.
- **Wood knots (2026-10-24):** a few small dark oval knots (one candidate per 40 cm cell, about a third of the cells) with faint rings, as in the photograph's occasional small knots; the grain arches are not bent round them yet.
- **Palm lichen drops (2x square):** round white drops from a jittered grid of small discs, denser in patches (like the photograph's clusters); whiter and rounder than the photograph's and a bit regular, which is closer to the photograph than the earlier blocky specks. Opt-in `PLANET_PROCEDURAL_PALM`.
- **Gravel stones (2x square):** the stones are now cool grey, purple-grey and dark (each its own tone) with a soft shaded edge (cavity shading from the height), on the sandy earth: reads as gravel; there are fewer stones than in the photograph (the fit's coverage), and the earth is a little too uniform. Opt-in `PLANET_PROCEDURAL_GRAVEL`.
- **Rock colour on the squares (2026-10-24):** pitted rock: `flat_rock` in `plate_bake.gdshader` paints the plates in the photograph's salmon-orange with soft mottling and only thin dark cracks (the height ramp had made them brown blobs): reads as the photograph's cracked orange rock; rock face and mottled: the white specks were removed (they were dotted noise), they are now soft dark mottled stone; the photographs' fine cracks and chips are not there. Pitted plates show a faint mosaic of 1.2 cm grain cells.
- **Rocks at 4x (2026-10-24):** the lump rocks looked like soft blobs when zoomed; `lump_bake.gdshader` now adds crisp dark flecks and pale quartz flecks from a WARPED noise (the warp breaks the cell-grid alignment that made L-shaped marks) and a per-pixel grain (`fleck_d`, `fleck_p`, `pixel_grain`): sharp small detail at zoom, with a density close to the photographs'; the photographs' larger cracks and colour patches are still missing.
- **Red soil and gravel at 4x (2026-10-24):** both were soft blur when zoomed; they now have crisp flecks from a warped noise plus a per-pixel grain: red soil has grit, pale quartz and many small red crumbs, gravel has grit, a lighter sandy earth and fewer pale specks. Still different: the photograph's red pebbles are larger angular chips and its gravel stones are far denser; the gravel now looks like terrazzo (evenly spread grit).
- **HANDOVER:** `AGENT_TASKS/087_procedural_surfaces_handover.md` explains the whole workflow (square scene, fit, sheet, export, bake, tune, checks), the generator families, the pitfalls and what to do next, so anyone can continue. Checks 2026-10-24 (final of this batch): `planet_check` 22 of 22, `visual_check` pass; forest walk defaults 14.9 ms GPU / 49.3 fps, `PLANET_PROCEDURAL_ALL` 14.8 ms / 47.9 fps.
- **Leaf litter at 4x:** `CRISP` 0.55 for the litter (it was 0): fine grain and sharper leaf edges; the leaves are still more regular and darker than the photograph's, with fewer big pale-green ones.
- **Bark at 4x (maple, oak; 2026-10-24):** `crisp` now also adds angular dark crumbs and pale scales from a warped noise (`crumb_d`, `crumb_p` in `bark_bake.gdshader`): maple at 4x has the photograph's angular flecked grain and its dark brown tone, oak keeps its sharp flake edges. These are the DEFAULT bakes of the shipped barks, so the game's oak, maple and cedar are sharper than before.
- **Wood height (2026-10-24):** the stored height is no longer the fitted ripple: it is derived from the painted grain (dark lines low, seams and pores lower), so the lit-height square now shows fine grain lines like the photograph's (finer and more regular than its coarse rough grain) instead of water ripples. This was the main remaining difference of the wood.
- **Palm height (lit square):** fibre streaks in the height cut to 0.4 and the stretch to 1.1: ring edges with subtle vertical streaks like the photograph's; the photograph also has fine scratches and scrapes the height lacks. Red soil height is a regular bump pattern against the photograph's coarse broken relief; gravel stones sit well on a bumpy earth; litter height is soft.
- **Red soil height (2026-10-24):** the stored height is now a rough crumbly relief from a warped noise (broad lumps of 3-9 cm plus a rough surface) instead of the regular fine bump pattern: close to the photograph's coarse broken relief on the lit square (contrast reduced after the first look). A terraced variant made contour lines and was dropped.
- **Lit height of the shipped barks (2026-10-24):** oak, maple, ash are close to the photographs in character and scale on the lit-height squares; cedar had the right vertical grain with weak contrast: `HEIGHT_SPREAD` cedar 1.6 (the default bake of the shipped cedar changes: deeper relief). The photographs are the standard to keep.
- **Rock heights (lit squares, 2026-10-24):** the Voronoi crack network was a net of straight white polygon lines; it is now thin (width x0.22) and only in places (a coarse mask, depth x0.35): the rock face's cracks are thin like the photograph's. The webbed rock still shows weak polygon-like lines from the fit's own crease terms; the boulder has a dotted loop outline and a couple of flat clipped patches (its crease layer and height range); the mottled rock's fine rough relief matches.
- **Boulder height fixed (2026-10-24):** the dotted loop outline was the rubble layer following a crease the boulder's height does not have (now gated by the crease depth) and the flat grey patches were clipped heights (`LumpBaker` widens the stored height range): clean mottled relief like the photograph's, a little softer. The webbed rock still shows faint polygon lines.
- **Webbed rock height (rock_06):** crack depths cut in the fit (`vor_depth` 0.07, `crease_depth` 0.04, edited in `fits/rock_06_lump.json` and re-exported): a calm smooth rock with faint cracks like the photograph; its two deep diagonal cracks are missing.
- **Pitted rock at 2x (2026-10-24):** the grain-cell mosaic is gone (grain cells 2.4 and 5 cm) and the plates have crisp dark pits, grey lichen patches, small yellow-green flecks and a pixel grain on the salmon stone (`flat_rock` in `plate_bake.gdshader`): the same character as the photograph, sparser; the cracks are still wider and softer than the photograph's thin yellow-edged cracks.
- **Pitted rock cracks thinned (1x square):** cracks x0.22 wide and a thinner rim: a thin crack network like the photograph's with a few thick shadow bands remaining.
- **Ash moss (2026-10-24):** the photograph has green moss and grey lichen on the tile edges; `moss_share`/`moss_colour` in `bark_bake.gdshader` (`BarkBaker.MOSS` ash 0.55) put ragged green bands on both edges (one band across the tile seam on a trunk), partly transparent and with grey lichen flecks: the same layout as the photograph's, smoother and flatter than its fluffy moss. This was the largest remaining difference of the ash. Opt-in `PLANET_PROCEDURAL_ASH`.
- **Fluffy ash moss:** the moss is clumped at three sizes with bright tips, dark gaps and a pixel grain (`clump`, `grain_m`): it reads as moss at 1x on the tile edge. Opt-in `PLANET_PROCEDURAL_ASH`.
- **In the game now:** the oak, maple and cedar barks are procedural (baked at load from `bark_fits.gd`, fitted with the detail-profile loss; `PLANET_PHOTO_BARK=1` returns to the photographs); every other bark and all rocks are photographs (`PLANET_PROCEDURAL_ROCKS=1` bakes the rocks). Always compare with `bark_viewer.tscn` (same lichen on both trees).

## Reviewing animation videos with a model that sees video (2026-12-06)
- Two local reviewers exist. `tools/video_review/review.py` (Qwen3.5-9B via llama-server, port 8099) sees contact sheets (frames tiled), i.e. images. `tools/video_review/videochat3.py` uses **VideoChat3-4B** (MCG-NJU, from the h3-studio QA feature, `E:/repo/h3-studio/backend/qa.py`), which takes the **video itself**: `PYTHONIOENCODING=utf-8 HF_HUB_OFFLINE=1 TRANSFORMERS_OFFLINE=1 E:/repo/wan2.1gp/.venv/Scripts/python.exe tools/video_review/videochat3.py CLIP.mp4 [--prompt "..."]`.
- Set-up facts: stop llama-server first (it holds ~11 GB; VideoChat3 needs ~8 GB of the 23 GB). It must run **offline and pinned to revision 37fa901e...** (the one h3-studio patched): the first run without that moved `refs/main` of `E:/repo/ai_models/transformers/models--MCG-NJU--VideoChat3-4B` to a newer upstream revision and began downloading ~8 GB of weights (stopped; the ref, the partial `.incomplete` blobs and the new snapshot / modules folders were removed). If `refs/main` is not `37fa901e...` again, set it back.
- Use short clips of one action (3-8 s; cut with ffmpeg) and ask for a description plus a list of problems, not yes/no questions. On the item-pickup test video (`tests/manual/items/item_lab.tscn -- --item-check --third --side`, or `--hand-cam` for a close camera on the right hand) it ran in about 1 min per clip but was **not reliable**: it invented actions (an apple on the floor, items thrown) and answered every yes/no question with "natural, no clipping", so it did not catch the exaggerated `Melee_Hook` lunge or the skin showing through the shirt that the contact-sheet model and a look at the frames did. Treat both models as a regression eyeball, the lab's numbers as the ground truth.

## Hand grip performance and animation joint checks (2026-12-10)
- **The grip's hot path is C++** (`ItemSurfaceNative`, `HandContactNative`, `GripLogicNative`, `HandPoseNative`, `ThumbPoseNative` in `native/planet_crust`); `hand_hold_ik_modifier.gd` keeps the script as fallback and reference, switched by env vars (`NONATIVELOGIC`, `NONATIVEPOSE`, `NONATIVEPOSES`, `NONATIVESURF`, `NONATIVECLIP`...) and compared by `SURFCMP`, `CLIPCMP`, `LOGICCMP`, `RELAXCMP`, `THUMBCMP`. After any change to those classes rebuild both libraries (`--double` too). Packed arrays are passed by reference in GDScript: `.duplicate()` an input before running the script version of a comparison, or the two answers alias.
- **A grab must stay well under a physics tick** (16.7 ms): over it the engine runs catch-up ticks and the frame rate collapses (the user saw 6 fps in `hand_grab_lab` run from the editor, whose debugger adds to every tick). Run `FPSLOG=1 ... hand_grab_lab.tscn -- --auto-demo` windowed: it prints the fps, the worst hand pass and the microseconds by phase (`phase_worst`). The grip's search budgets (`REFINE_BUDGET_US`, `SHAFT_FRAME_BUDGET_US`) apply to windowed runs only; the labs' contact view (5 ms a look) waits for a short pass. Keep the worst pass under about 8 ms.
- **The double engine crashes on this project only because of tressfx** (single-precision DLL): rename `addons/tressfx/tressfx.gdextension` to `.off` while running it, restore after; start the exe with PowerShell `Start-Process`.
- **What needs the double engine, and what not to commit (2026-12-12):** only the voxel / Earth-size planet work (and planets above about 1,000 km) needs `E:\Godot\double`; the climb system, the playground and the labs run on the stock engine too. The double editor rewrites `project.godot` (adds `"Double Precision"` to `config/features`) and the workaround renames `tressfx.gdextension` to `.off`: **do not commit either** (`git checkout project.godot`, rename the extension back). `.gitignore` covers the `addons/tressfx/bin/~*` leftovers of a locked DLL and `override.cfg`. The proper fix is a double-precision TressFX build (or a double entry in the extension), not yet done.
- **Godot 4.8 (2026-12-14):** the stock engine is `E:\Godot\4.8` (the check scripts default to it; 4.7.2 stays in `E:\Godot\4.7.2`). The double engine was rebuilt from the 4.8-stable source in `E:\Godot\double48` (a git worktree of `E:\Godot\double\src`; the `voxel` and `voxel_planet` modules copied in, the rendering-server patch applied; `scons platform=windows target=editor precision=double accesskit=no angle=no`, needs `pip install zstandard` in the venv): `E:\Godot\double48\bin\godot.windows.editor.double.x86_64.console.exe`. The native library built against 4.7 loads on both. `project.godot` still says 4.7 until the 4.8 editor saves it (do not commit that line change with other work). `planet_check` on 4.8: all pass except `noise_golden_check` (it failed before the upgrade too).

- **Playground performance (2026-12-12):** the player's head hair is a mesh (`HumanAvatar.saved_hair_lod`, level 1 = 2.9 M primitives, level 2 = 1.0 M, none = 0.33 M); the climb itself costs about 60 microseconds a frame. A "10-17 fps" report was an editor still running old scripts plus other load; on the 4090 level 1 holds 60 fps. The playground HUD shows fps, ms, draw calls, primitives and hair state; `-- --bald` leaves the hair off, `-- --perf` prints frame costs, `--no-climb --no-v2 --no-world --off-handik --off-ledge --off-lines` bisect a cost. Restart the editor after a native rebuild or when scripts look stale.
- **Animation snap checks** (`docs/animation_joint_checks.md`): `tests/manual/animation/animation_joint_check.tscn` samples every `moves` clip and flags per-joint snaps and loop seams (`ANIM_JOINT_CHECK PASS|FAIL`); `--joint-log` (`=trace`) in `item_lab` and the foot IK v2 lab records the final pose with `skeleton_joint_recorder.gd`; `scripts/trace_joints.sh` analyses a trace. Known: `unarmed_stair_down` has a hard loop seam (legs 32-96 deg in one frame); one-frame forearm/hand turns of 124-138 deg around the floor stone and after a throw are located but not root-caused.

## Climb animations and the run's inertia lean (2026-12-10, branch `climb-grab`, not yet tested live by the user)
- **The Mixamo hang clips had silently stopped loading** (`ClimbClips.hips_track` only knew `Hips` / `pelvis`; the rig's is `mixamorig_Hips`): `clips_ok` was false and the climb ran IK-only with the fall clip. `tests/manual/climb/clip_info.tscn` prints what each clip does and `-- --list` the library; check `clips_ok` when the climb looks wrong.
- **What the climb does now** (`actors/player/climb/player_climb.gd`): the hands' and feet's IK fade in and out over `IK_FADE` (a step from 0 to 1 snapped the legs 40-135 deg at every grab, let-go and leap); the foot IK v2 gives way meanwhile and its **pelvis drop is held at zero** (a weight of 0 still drops the pelvis towards a floor far below the feet: 0.4 m in a standing grab); the lowering is its own reversed clip `climb_down` (AnimationPlayer's `from_end` lost the blend); after a climb every clip blends in over at least 0.3 s (`PlayerBody.climb_exit_blend_until_msec`); the pull-up / lowering bulge 10 cm out from the wall; **a standing grab** (jump key at a wall with a ledge 1.7-2.6 m up: `idle_to_braced_hang` as `climb_stand_grab`, then the body rises into the hang); a catch far from the hang place settles over up to 0.45 s.
- **Grading it:** `scripts/check_climb.sh` (the ledge lab now grades every phase's snaps through `skeleton_joint_recorder.gd`: turn <= 80 deg, move <= 50 cm, body-wide jumps <= 2 a frame-phase, plus the wall clipping and the standing grab's hands on the ledge); `-- --climb-check --climb-shots --shot-side --shot-dir=DIR` (windowed) takes the shots. Known left: wrists / the left foot go up to 12 cm into the wall block for a few frames at the hang and the let-go (bone origins, the skin is more), the lowering's first leg frames turn up to 77 deg (an IK knee flip).
- **Inertia lean** (`PlayerInertiaLeanModifier`, made by `Player._update_inertia_lean`; off in first person, while stunned, rolling or climbing): the chest leans the way the body accelerates (speeding up, braking, a reversal, a turn), up to 18 deg at a run, the head stays level; `tests/manual/locomotion/direction_change_lab.tscn -- --direction-check [--no-lean] [--shots --shot-dir=DIR]` runs a sprint forward / reverse / strafe / diagonal / stop and grades the lean and the snaps. There is **no run-to-stop, 180-degree turn or start clip in the player's library**; the project has `assets/models/action_adventure_pack/run to stop.fbx`, `left turn.fbx`, `right turn.fbx` (Mixamo) that could be retargeted the way `ClimbClips._retarget` does it, and a real plant-and-turn would need the foot IK to know about it.

### Run stop

Letting go of the keys at sprint pace (>= 4.2 m/s, a sprint in the last 0.4 s) plays the pack's `run to stop` clip (`unarmed_run_stop`, in place, 0.9 s) while the body slides to a halt at `Player.RUN_STOP_DECEL`; pressing a direction again ends it (`PlayerBody.stop_action`). `Player.run_stop_enabled` switches it off. Graded by `direction_change_lab` (`stop_frames`, speed 1 s after release). The pack's `left turn`/`right turn` are 90-degree turns in place (see `TURN_CLIPS_ENABLED`); there is no clip for turning while running, so that stays the inertia lean. Not tested live yet.

### Climb: the mid-air catch (mode, anticipation)

- **Mode:** `PlayerClimb.grab_mode` is `AUTO` (any ledge in reach is caught while the body is not rising faster than 3.5 m/s) or `KEY` (only while `grab_key_action`, `jump` by default, is held). Project settings `gameplay/climb/air_grab_mode` (`"auto"`/`"key"`) and `gameplay/climb/air_grab_action` set the defaults. The standing grab and the lowering from an edge are unchanged (jump / crouch / E).
- **Anticipation:** in the air `PlayerClimb._predict_grab()` follows the flight as a ballistic arc (current velocity, gravity) every 3rd physics frame and asks `ClimbProbe.find` at each 0.05 s step where the body has stopped rising fast, as the catch will. When a catch is predicted within 0.5 s the hands' IK rises toward the hooked hold (weight up to 0.85, the same `_ik_blend` the catch continues from, so there is no pop); if the prediction is lost the IK fades out as after a climb. `anticipate_enabled` turns it off.
- **Lab:** `climb_lab --climb-check` grades it (reach frames and weight at the catch, no prediction in a jump into open air); `--grab-key` runs the lab in key mode (jump held), `--grab-key-no-hold` shows that a tapped key never catches.

- **Foot log:** `climb_lab --demo --foot-log=PATH.csv` writes every leg joint of the final pose (after all modifiers, read from `Skeleton3D.skeleton_updated`) per frame with the foot IK targets and the leg state; `scripts`-style analysis (second differences, direction reversals, hips-relative) found the toe shake as 5 mm steps of the old 0.04 rad pitch search and a pitch flip between ways; the toe clearance pitch is now solved exactly (`ledge_hand_modifier._clear_angle`), keeps its direction, and a dangling foot droops toes-down.

- **Adapt time:** after a catch the body needs `PlayerClimb._adapt_len` (drawn 0.5-1.6 s, x0.45 for a calm entry, up to +0.7 s for a hard catch) before it shimmies, pulls up or leaps (`ready_for_input()`; crouch to let go stays available). Meanwhile the whole window is a slow settling animation: the hips dip and recover (`_landing_dip`) and the body relaxes down from a slightly high start in a few small pulls (`_settle_offset`), the legs swing out of the catch (`ClimbFootSteps.kick`) and a foot or two take one slow step (`slow_step`), the hands take their holds one after the other (lift 2.2 cm, slide up to 3.5 cm, `_regrip` + `ClimbHandShuffle.nudge`), the torso shifts its weight and, in third person, the head checks each hand. `climb_lab` waits for `ready_for_input()` before it shimmies.

### Free climbing (edges on any wall)

- **Hop:** in a hang, with a direction held, the action key (jump) hops to the next edge that way (`PlayerClimb._try_hop` -> `State.HOP`): up, down, along the wall or diagonal; none there: the leap as before. Forward alone still pulls up onto a top; crouch lets go. `free_climb_enabled` switches it off.
- **Edges:** `ClimbProbe.find_next` / `ClimbProbe.find` (the mid-air and standing catch fall back to `_find_edge`) find an edge by ray casts only, on any geometry, no hold nodes: a vertical face under a flat top, 0.08 m deep and 0.28 m wide with 0.3 m free above for the hands. The candidates are a fine grid over the wall (0.08 m), kept inside a 49 degree fan of the held direction and honouring its up / down / side part, nearest first. Reaches: up 1.65 m, down 2.1 m, along 2.0 m.
- **Hop animation:** the body goes from the held edge to the next with a crouch and spring (up) or a drop (down); each hand lets go and takes the next edge in turn (the leading hand first; going down the hands come last); the feet keep the climbing stance; a short adaptation follows.
- **Lab:** `climb_tall_wall_lab --tall-check [--yaw=DEG] [--real-input] [--video]` (`--real-input` presses the real move_* and jump input actions instead of the player's input override; `--keys` sends InputEventKey events made from the project's own key bindings through Input.parse_input_event (the keyboard path, not action_press); `--human` also stops using the climb's own edge search to choose: it looks at the wall (rays cast from a viewpoint in front of it, grouped into the shapes that stand out from the wall's surface by their depth: nothing is read from how the wall was built and the climb's edge search is never asked), holds one of the eight key directions toward an edge in reach, presses jump, releases the direction when the hop starts, and checks the hop went the way the keys said) builds a 14 m wall with 53 small tiles (none marked as a hold), climbs it to the top with up + action (going round gaps), pulls up, lowers over the edge, hops sideways and diagonally, climbs down and drops; it passes at any wall angle; `--junk` makes the props every size (0.4-1.0 wide, 0.1-0.35 high, 0.12-0.45 deep).

- **Direction hint (like Uncharted):** hanging with a direction held that has a vertical part (up, down, diagonal) and the action key not pressed, `PlayerClimb._update_hint` looks (5 times a second, `ClimbProbe.find_next`) for an edge that way; if there is one the nearer hand stretches 42% of the way toward it (`HINT_REACH`, over about a quarter of a second), the head looks that way (third person), shimmying is held off, and letting go of the direction brings the arm back. Pressing the action key carries the stretched arm into the hop. `hint_enabled` switches it off. `climb_tall_wall_lab` checks it (the arm stretches fully, the hand rises over 20 cm, nothing hops, it comes back).
- **Hop speed:** a hop takes `(0.7 + 0.42 x distance) s` (x 0.88-1.15), 1.5 times the first version, and the settle after it is 50% of an adaptation (`HOP_ADAPT`); the tall wall is climbed at about 0.6 m/s up and 0.55 down.

- **Head look:** in third person the head faces the direction held while hanging (up, down, diagonal; `PlayerClimb._look_dir`): after a reaction time drawn each time the direction is taken up (0.04-0.28 s), by a strength drawn each time (0.75-1.2 x: to the side 0.6 rad, up 0.32 rad, down 0.22 rad), with a slow wander on top, stronger when an edge is there. Pure sideways keeps the shimmy's head turn toward the reaching hand.

- **Continuous climbing (task 109, Assassin's Creed style):** while hanging, the action key held down (more than `HOP_REPEAT_AFTER` 0.3 s) repeats the hop by itself at every ready moment, to the edge in the direction held; a tap hops once as before. `PlayerClimb.continuous_hop` switches it off. `climb_tall_wall_lab` has a `hold` phase (action key + forward never let go: 4 hops, 3.5 m).

- **Native edge finder (task 109):** `ClimbProbeNative` (`native/planet_crust/src/climb_probe_native.cpp`) is `climb_probe.gd` in C++ (`find`, `follow`, `find_below`, `ground_within`, `find_next`; same numbers). `ClimbProbe` calls it when the library is loaded and runs its own script as the fallback (`ClimbProbe.use_native = false` forces the script); `climb_tall_wall_lab` compares the two on 24 queries (`native=0/24`). Rebuild both precisions after a change (see "Build trouble on Windows").

- **Gap leaps (task 109):** a tap of the action key while hanging, with no edge within a hop's reach but one within `LEAP_REACH_SCALE` (1.75) times it in the direction held, jumps for it (`PlayerClimb._try_gap_leap`): the body lets go on a ballistic arc worked out to end at that edge's hang place (rising slowly at the end, flight at least 0.42 s, 4.2 m/s along the wall at most, 8 m/s up at most), faces the wall, the arms rise toward it (the jump catch's own anticipation) and `_leap_flight` takes hold of the edge aimed for (`_catch`). A held key only hops, never leaps. `leap_enabled` switches it off. `climb_tall_wall_lab --gaps` is a sparse wall (tiles 3 m apart, rows 2.2 m) climbed by leaps only (`--human --keys --gaps`: 5 leaps up to 12.3 m).

- **Corners (task 109):** a sideways hop with no edge along the wall asks `ClimbProbe.find_corner` (native only, `ClimbProbeNative.find_corner`): an **outside** corner (the ledge's face and top run out, a face at a right angle takes it on: the new ledge looks the way the travel goes) or an **inside** corner (a wall at a right angle ahead along the way, the top running to it: the new ledge faces back). It goes as a hop (the normal turns with the hop, the body faces it). `PlayerClimb.corners_enabled`, `corners_made`. `climb_corner_lab.tscn -- --corner-check --corner=out|in` hangs on a ring ledge round a pillar / round the inside of a room and goes right until it has made 4 corners (`CORNER_CHECK PASS`).

- **Grip (task 109, slipping and falling):** `ClimbGripNative` (native, `climb_grip_native.cpp`) is a store that drains while hanging (0.012/s) and with each hop (0.03) / leap (0.08), recovers on the ground (0.35/s); under 0.3 a hand slips now and then (`PlayerClimb._start_slip`: the hand lifts off and shakes back, the body drops 10 cm and comes back, the legs kick), at 0 both let go and the body falls (no catch for 1.5 s). **Off by default**: `gameplay/climb/grip_loss` (ProjectSettings) or `PlayerClimb.grip_enabled`. `climb_corner_lab.tscn -- --corner-check --grip-check` checks a slip, the fall and the recovery.

- **Ladders (task 109):** `ClimbLadder` (`actors/player/climb/climb_ladder.gd`, a Node3D, +Z out of the wall) builds two rails and rungs 0.3 m apart; the rungs are `climb_hold` holds, so the existing hold-wall climb (`ClimbWall`, hand over hand, foot over foot, onto the ledge at the top) climbs it. `climb_wall_lab.tscn -- --wall-check --ladder` climbs one up, down and over the top (`WALL_CHECK PASS`; the feet's worst error on a ladder is 0.6 m: known, to be tuned with the clips). Poles / pipes (a body hugging a cylinder) are not done: they need their own grip pose.

- **Kimodo clips into the game (task 109):** `tools/climb_anims/generate.py` makes Kimodo SOMA clips (prompts in `tools/climb_anims/clips.json`; text encoder server on :9550 needed, see memory `kimodo-text-encoder-needs-llama-mirror`), `soma_bvh_to_json.py CLIP.bvh OUT.json` turns the BVH into the SMPL-X-shaped JSON `GvhmrPack` retargets (the 22 body joints; Neck2 folded into the head), then `godot --path . res://tests/manual/animation/gvhmr_retarget.tscn -- source_json=res://...json "target_manifest=res://assets/models/mixamo_characters/X Bot.character.json" output=res://...res hands=relaxed` (a scene, not `--script`: `tools/retarget_cli.gd` fails to compile outside the game because autoloads are missing) and `gvhmr_viewer.tscn` renders it (`target_model=... clip=... at=SECONDS shot=PNG`). Tried 2026-12-11 on KimodoCrouchIdle: the pose reaches the X Bot.

- **Generated animation pack (task 109, 2026-12-11):** HY-Motion 1.0 (Lite; `E:\repo\HY-Motion-1.0`, own `.venv`, `local_infer.py --model_path ckpts/tencent/HY-Motion-1.0-Lite --input_text_dir prompts --output_dir output/<pack> --disable_duration_est --disable_rewrite --num_seeds 2`, env `USE_HF_MODELS=0`; the id after the second `#` of a prompt must be an integer; clips land in `output/<pack>/<json key>/`) made 41 traversal prompts x 2 variants. It follows climbing / leap / vault prompts far better than Kimodo (Kimodo's wall and hang prompts came out as a standing figure swaying: kept in `E:/repo/kimodo/generated/climb`, not used). Pipeline: `tools/climb_anims/hy_npz_to_json.py` (HY npz -> the SMPL-X json), `hy_pack.py <pack>` (all clips + stick previews), `stick_render_json.py` / `stick_render.py` (previews: Blender cannot render a bare armature), `review_pack.py <pack>` (VideoChat3 over the previews: a lenient reviewer, it echoes the prompt: judge by eye too), `install_pack.py <pack>` (copies the jsons into `assets/animation/gvhmr_pack/json/HY_<Name>_s<seed>.json` and the catalog; the curated first variants are rated `usable` and loaded with the GVHMR pack, the rest `unrated`). The prompts and names live in `E:/repo/HY-Motion-1.0/prompts/pack1.json` and `prompts_names_pack1.json` (copied to `tools/climb_anims/hy_pack1_prompts.json`).
- **The climb plays generated clips (task 109):** `PlayerClimb.GENERATED_CLIPS` (the four `HY_Leap*_s0` clips) are added to the player's `moves` library at setup (`GvhmrPack.add_named`, the whole pack stays off), and a gap leap plays the one for its direction (`_leap_clip_for`), quicker (1.8x) than made. `generated_clips_enabled` switches it off; a missing clip leaves the old pose. `climb_tall_wall_lab --gaps` fails if they are not in the library.

- **Vaulting (task 109):** running (>= 2.2 m/s) at an obstacle with the sprint key held (or tapping jump) near it, `PlayerClimb._try_vault` goes over it when `ClimbProbe.find_vault` (native) finds a face ahead with a flat top 0.45-1.3 m over the feet, at most 1.2 m deep, nothing at head height in front, ground to land on (<= 1.2 m lower, room above): `State.VAULT` carries the body on an arc over the top (0.55-1.1 s by depth), facing it, playing the generated `HY_VaultLow_s0` / `HY_VaultWaist_s0` clip (in place), landing at 85% of the run speed. `vault_enabled`, `vaults_made`. `climb_vault_lab.tscn -- --vault-check` runs at 0.6 / 0.9 / 1.2 m blocks and a 1 m deep one (vaulted and landed beyond) and a 2 m deep one and a 1.7 m wall (not vaulted).

- **Landing roll (task 109):** `Player._update_landing_roll`: landing after falling faster than `landing_roll_speed` (7.5 m/s, a drop of about 3 m) while moving (a run, or a direction held) goes into the roll along it (`_begin_roll`, the roll key's own code); `landing_roll_enabled`, `landing_rolls`. `climb_vault_lab -- --land-check` (3.4 m and 4.5 m drops roll, 0.9 m does not).
- **Wall running (task 109):** in the air, sprint held, >= 4.2 m/s along a wall beside the body (`ClimbProbe.find_run_wall`, native: near-vertical wall within 0.75 m at knee, chest and head, clear ahead), `State.WALLRUN` runs along it up to 1.3 s (rises 2.2 m/s at the start, sinks 4.5 m/s^2, kept 0.4 m from the wall), plays the generated `HY_WallRun_s0` (in place), and ends by time, the wall ending, or the action key (a kick off: away from the wall and up). `wall_run_enabled`, `wall_runs_made`. `climb_wallrun_lab.tscn -- --wallrun-check` (about 7 m on either side).

- **Sliding (task 109):** crouch tapped while sprinting at >= 4.3 m/s on the ground: `State.SLIDE` slides the body along its run for 0.9 s (speed falls to zero) feet first, in the crouch capsule (`_update_capsule`), by the player's own `move_and_slide`, playing the generated `HY_SlideFeet_s0`; the action key jumps out of it; it ends standing. `slide_enabled`, `slides_made`. `climb_vault_lab -- --slide-check`.

- **Poles and pipes (task 109):** jump (grounded: a tap; airborne: held) with a thin vertical pole within 0.9 m ahead (`ClimbProbe.find_pole`, native: hit straight on, missed 0.3 m to either side, there 0.7 m above and below the chest, at least 1.8 m of it) takes hold: `State.POLE`, the body hugs it (0.3 m out), forward climbs (1.5 m/s), back slides down (2.4 m/s), left / right goes round it, the action key jumps off backwards, crouch lets go, past the top it steps over; plays the generated `HY_PoleUp_s0` scrubbed by the climbing speed. The pole\'s ends are looked for again every 0.2 s as the body climbs. `pole_enabled`, `poles_made`. `climb_vault_lab -- --pole-check` (a 7 m pole: up 3.75 m, down, round, off).

- **Fall-catch clip (task 109):** a catch out of a fall faster than `FALL_CATCH_SPEED` (5.5 m/s) plays the generated `HY_FallCatch_s0` for the grab moment of the hang instead of the standard grab clip (`_catch_clip`, `fall_catches`). `climb_corner_lab -- --corner-check --grip-check --hard-catch` checks it. The slip clips (`HY_SlipOneHand`, `HY_SlipFall`) and the other generated hang / pull-up clips are installed but not played: a clip over the hang would undo the hands' IK on the ledge.

- **Hard landing and ropes (task 109):** landing from a fall of 7.5 m/s or more standing still (no direction, no run) plays the generated `HY_HardLand_s0` as an action clip (`Player.hard_landings`; moving, it rolls); `ClimbRope` (a thin vertical collider hung from its origin) is climbed by the pole code, a radius under 5 cm plays `HY_RopeClimb_s0` (`POLE_ROPE_RADIUS`); the pole / rope clip is scrubbed back and forth by the climbing speed (its loop would pop the hips\' height). `climb_vault_lab -- --land-check` (a fourth case: standing still), `-- --rope-check`.

- **Ziplines (task 109):** `ClimbZipline` (a Node3D in group `zipline`, `end` an offset in its space) is a taut line; the action key with it within 0.9 m of the hands (2 m over the feet) takes hold (`State.ZIP`), rides it speeding up to 8 m/s (faster downhill) hanging in the generated `HY_HangIdleA_s0` (arms overhead), the action key lets go early (a hop off forward), the end drops the body with its speed (`ziplines_ridden`). `climb_vault_lab -- --zip-check`.

- **Reviewing a clip on the character (task 109):** `tests/manual/animation/hy_clip_viewer.tscn` (`-- [prefix=HY_] [only=A,B] [target=...character.json] [seconds=2.6]`, recorded with `--write-movie`) plays every catalog clip rated `usable` with the prefix, one after the other with its name on screen, on the Y Bot, and prints `REEL_MARKS` (clip, start second) for cutting the movie. Stick figures flattered some clips: on the character `HY_HangIdleTired` flies sideways, `HY_WallDown` is a squat and `HY_LadderDown` a bend, so they are unrated. The slip clips (`HY_SlipOneHand`, `HY_SlipFall`) look right on the character (hang, swing, fall backwards) but a clip over the hang undoes the hands\' IK and the exit from a grip fall resets the body\'s airborne state, so the climb does not play them yet.

- **Climbing clips end where they began (task 109):** the catalog entry flag `flatten_y` (set by `tools/climb_anims/install_pack.py` for the pole, ladder and wall-up clips) takes the straight-line rise of the hips off the retargeted clip (`GvhmrPack._remove_vertical_trend`): the pole clip rose 1.06 m, the ladder 0.72 m, wall-up 0.50 m between its first and last key, so a loop or a scrub popped the body by that much (now 0.00). `hy_clip_viewer.tscn -- report=1 only=A,B` prints the hips' height range and the loop pop per clip. `HY_RopeClimb` is unrated (the hips drop to the floor mid-clip) and is not loaded: a rope uses the pole clip.

- **Second HY-Motion pack and automatic picking (task 109):** `pack2` (16 prompts x 4 seeds: ropes, ladder down, wall down, hang swing / tired, shimmies, wall up, a low slide, a pull-up, a drop to hang) was generated with several phrasings per feature and `tools/climb_anims/pick_best.py pack2` scored every variant from its motion data (hips never more than 0.5 m under where they began, the feet not through the floor, the torso upright (mean >= 0.75, never under 0.55: a lying or flipping body is not a climb), the limbs smooth) and picked the best seed per prompt (`hy_pack2_picks.json`; `install_pack.py pack2` rates the picks `usable`). Its first scoring missed a body lying on its back and one that flipped: found on the character, so the upright test was added. Results: no variant of "climb down a wall" / "climb down a ladder (b)" passes (the body folds), so those stay unrated; the rope (`HY_RopeC_s0`), the hang swing / tired, a lower slide (`HY_SlideLow_s2`, used by the slide in place of `HY_SlideFeet`) and others are usable. The climb plays `HY_RopeC_s0` on ropes and `HY_SlideLow_s2` in slides. `gvhmr_library_check` no longer flags a slide or a roll for low hips.

- **Rounded edges (task 109):** the edge finder's "flat top" test was relaxed from `normal.y >= 0.9` to `>= 0.8` and the top may fall away 6 cm (was 4) over the hand's width and depth (`FLAT`, `FLAT_TOLERANCE` in `climb_probe.gd` and `climb_probe_native.cpp`, kept the same): a 20 cm pipe on brackets is found from below as a ledge, hung from and hopped along (`climb_corner_lab -- --corner-check --pipe-check`: 3.6 m in 8 hops). All the other labs pass with it.

- **The slip plays a clip (task 109):** during a slip (`_slip_age < SLIP_TIME`) the hang's base animation is the generated `HY_SlipOneHand_s0` (in place, `slip_clip_enabled`), the hands stay on the ledge by IK: `climb_corner_lab -- --corner-check --grip-check` measures the held hand's distance from its hold during the slip (0.037 m, limit 0.10) and fails above it. If a future clip pulls the hands off the ledge, switch it off.

- **Climb-down clips by reversal (task 109):** HY-Motion made no usable "climb down" (every variant folds the body), so `install_pack.py` adds derived catalog entries (`HY_WallDownR_s1`, `HY_WallDownRA_s0`, `HY_LadderDownR_s0`): `"source"` names the climb-up clip whose JSON is used and `"reverse": true` plays it backwards (`GvhmrPack._reverse_animation`, every key at length - its time). On the character they are upright and alternate arm and knee (checked on the reel footage: a contact sheet, not the video model). They are in the catalog (`usable`, so loaded with the pack); the climb itself does not play them (a hop down is the hang clips plus the hand IK).

- **Cover (task 109):** crouch with a low wall (face hit at the knee and waist, a flat top 0.6-1.5 m over the feet, within 1 m ahead; `ClimbProbe.find_cover`, native) takes cover: `State.COVER`, crouched, the body kept 0.42 m from the wall with its back to it, left / right slides along it (1.7 m/s, the wall's face is looked up again every frame, the cover ends where the wall does), the player's own crouch clips play; crouch again, the action key, or forward (away from the wall) leaves. `cover_enabled`, `covers_taken`. `climb_vault_lab -- --cover-check`. Balance-beam turns: not built on purpose (the controller keeps the body facing the camera heading, a reversed direction is a backpedal; a pivot fights that, see `AGENT_TASKS/109`).

- **The states' motion maths is native (task 109):** `ClimbMotionNative` (`climb_motion_native.cpp`) holds the pure maths of the new states: the leap launch solver, the vault arc, the slide's speed, the wall run's step, the pole's pose, the zipline's advance and the cover's velocity. `ClimbMotion` (`climb_motion.gd`) calls it when the library is loaded and keeps the same formulas in script as the fallback (`ClimbMotion.use_native = false`); the numbers are handed over in each call. `PlayerClimb` keeps the input, the states and the transitions (GDScript). `climb_vault_lab -- --motion-check` compares native and script on 3200 random draws (difference under 1e-5). Together with the probes (`ClimbProbeNative`: edge, next, corner, vault, run wall, pole, cover) and `ClimbGripNative`, every computation of the climb's new features is in C++; what stays in script is input reading, the state machine and node / animation calls.

- **Hang variants (task 109):** in a long idle hang (ready, not shuffling) the body plays a generated clip now and then (`HY_HangSwing_s0`, `HY_HangTired_s0`, for at most 3 s, 6-12 s apart, drawn), as the hang's body animation with the hands on the ledge by IK (`_update_hang_variant`, `hang_variants_enabled`, `hang_variants_played`). `climb_corner_lab -- --corner-check --variant-check` (a variant plays; the hands stay within 10 cm of their holds). The shimmy and wall-up clips are still catalogued, not played: a shimmy's body motion is already made by the hand-first cycle and the leg stepping, and a clip over it would fight both.

- **The kinematic states live in C++ (task 109):** `ClimbStatesNative` (`climb_states_native.cpp`) holds the state of the vault, the zipline ride, the pole climb and the wall run (begun with the numbers `PlayerClimb` hands over, stepped once per physics frame) and returns, per step, where the body goes, how it faces, whether the state has ended and with what velocity; it calls `ClimbMotionNative` for the arcs and speeds. `PlayerClimb` (GDScript) now only reads the input, asks the probes, calls the native state, moves the node, plays clips and handles transitions in and out; the four states are off without the library (`_states == null`). The slide and the cover still use the player's own `move_and_slide` (physics: GDScript). The labs give the same numbers as before the port (vault four blocks, pole 3.75 m, zipline 12.6 m, wall run 7 m).

- **Slide and cover states are native too (task 109):** `ClimbStatesNative` also holds the slide (`slide_begin`, `slide_step`: the speed falling to a stop, `slide_done`: the end conditions given the speed after the move) and the cover (`cover_begin`, `cover_step`: the velocity along the wall and to the right distance from it, the facing, the leave conditions); `PlayerClimb` calls the engine's `move_and_slide`, the wall ray and the animation, and hands the results over. So all of the new states (leap, vault, slide, cover, wall run, pole / rope, zipline) keep their state and maths in C++; what stays in script is input, probing calls, node and animation calls, and the transitions into and out of the states. The original hop / mantle / hang / grab code of the climb (hand-over-hand, shimmy, adapt, hint, look) is unchanged GDScript.
- **The hang, the hop, the shimmy and the pull-up are native too (task 109):** `ClimbShuffleNative` (the hands along the ledge, was `ClimbHandShuffle`'s body), `ClimbFeetNative` (the feet's steps, sway and kick, was `ClimbFootSteps`'s) and `ClimbHangNative` (`climb_hang_native.cpp`: the settling after a catch, the regrip and slip, the shimmy step with its probe, the body's own movement, the head's look, the hint of the reach, the hop, the pull-up's pull / lean / slide / drop integrators and the hand and foot targets, the flight prediction) hold the state and the maths; `PlayerClimb` keeps the input, the transitions, the clips and the node and IK writes, and reads the moved state through properties of the same names (`_motion`, `_hint_amount`, `_regrip`, ...). `ClimbHandShuffle` / `ClimbFootSteps` stay as thin scripts over the native classes (their constants name the phases). Every draw from the shared `RandomNumberGenerator` is its own C++ statement in the script's order, so a seed repeats exactly: the 24 lab modes (`climb`, `tall` x5, corners, grip, pipe, variant, vault, land, slide, pole, rope, zip, cover, motion, wall run, wall, ladder, balance) print the same result lines to the last digit before and after the port. Without the planet_crust library the climb switches itself off (there is no script copy). `ClimbWall` (free climbing on holds, the wall and ladder labs) is native too (`ClimbWallNative`: the hold searches and the hand / body / foot state, the holds read from the nodes by object id each frame; `ClimbWall` is its face and writes the results to the node and the IK; both labs print the same numbers). The hand IK modifier (`hand_hold_ik_modifier.gd`) is mostly native already (`HandContactNative`, `HandPoseNative`, `ThumbPoseNative`, `GripLogicNative` do the skinning, the contact search, the finger and thumb poses and the grip logic); what stays in script is the per-frame orchestration and the arm solve, with the script copies of the native steps kept as the reference the labs compare against (`NONATIVE*` environment variables).
- **Turning on a balance beam (task 109):** while `PlayerBalance.balancing` the body faces the way the keys ask (relative to the camera) and the player's own body catch-up stands aside (`_catch_up_body_yaw` returns): `PlayerBalance._turn` takes the turn left at `TURN_RATE` (140 deg/s, native `ClimbMotionNative.beam_turn`, script fallback in `ClimbMotion`) through `Player.turn_body` (the camera stays), and the walk keeps only the share the turn left allows (full under 18 deg, none over 50 deg), so reversing on a beam is a pivot on the spot of about a second and then a walk. The beam detector now reads both of the body's axes (`_void_both_sides`): with the beam along the right axis mid-pivot it read "wide", dropped `balancing` and walked off the turn. Lab: `climb_balance_lab -- --balance-check --beam-turn` (`BEAM_TURN_CHECK`: one pivot, 180 deg at 140 deg/s, 0.06 m drift, walks back; `--balance-trace` prints it). Turn-in-place clips for the pivot are not used (`TURN_CLIPS_ENABLED` is off; the foot IK steps the turn).
- **Monkey bars (task 109):** the state `BAR` (`PlayerClimb._try_bar` / `_bar_step`, native `ClimbStatesNative.bar_begin / bar_step`): the action key under a `ClimbMonkeyBars` node (a `ClimbZipline` with its own group `monkey_bars`, level by default) takes hold of the bar with the hands 2 m up; forward / back (relative to the way the body faced when it took hold) move it along the bar at 1.3 m/s, the action key lets go forward (3 m/s, up 3.5), crouch drops, the end of the bar steps off. The pose is the generated cable hang (`HY_ZipHang_s3`): the generated monkey bars clip (`HY_MonkeyBarsB_s3`) tilted the body nearly flat while it moved. Lab: `climb_vault_lab -- --bar-check` (`BAR_CHECK`: grabs, moves 3.4 m in 2.65 s, still on the bar, crouch drops it). New `class_name` files need one `godot --headless --editor --quit` pass before a lab sees them.
- **Rope swing (task 109):** the state `SWING` (`PlayerClimb._try_swing` / `_swing_step`, native `ClimbStatesNative.swing_begin / swing_step`): the action key with the hands within 1 m of the free end of a `ClimbRopeSwing` rope (group `rope_swing`, `length` below the node) takes hold of it; the body is a pendulum on it (gravity / length, a little drag, the angle held to 1.35 rad), it keeps the speed it came with along the swing's tangent, forward / back pump it (stronger when pushing with the swing's own movement), the action key lets go with the tangent speed (+2 m/s up), crouch drops at 0.6 of it. `ClimbRopeSwing.swing_to` turns the drawn rope with the body. The pose is `HY_RopeSwing_s2` (pack 3: hands up, legs forward). Lab: `climb_vault_lab -- --swing-check` (`SWING_CHECK`: grabs, pumps to 0.93 rad, lets go at the bottom of a forward swing, lands 3.9 m on).
- **Rope with physics and hands on the line (task 109):** `ClimbRopeSwing` is a simulated rope (`ClimbRopeSimNative`: a verlet chain from the anchor, 0.25 m segments, distance constraints plus a little bending stiffness and damping, pushed out of the player's capsule (inelastically: the push keeps 15 % of itself as speed) and held above the floor). It is drawn as a 6-sided tube rebuilt every frame (`tube`), yellowish by default (`color`), and starts at the node's place on first use. The climb grabs it anywhere along it (`SWING_GRAB_RADIUS` 1.3 m from the hands), the pendulum is as long as the rope above that point, and while it swings the rope's node there is pinned to the hands, the part below hangs free. The overhead states (rope, monkey bars, zipline) now put the hands on the line by IK (`_grip_overhead`: each wrist a little under its grip point, the upper hand 0.22 m up the rope) and fit the body to the posed shoulders (`_fit_overhead`: the generated hang clips curl and lean the body, so a fixed hang height left the wrists 0.4-0.7 m from the line); `ZIP_HANDS_HEIGHT` is 1.75 m now (the most the arms reach). On the rope: forward / back alone CLIMB it (the pendulum shortens at 1.1 m/s up, lengthens at 2 m/s down, keeping its angular momentum; the hands take turns reaching up by IK, the pose is the calm hang (`HY_ZipHang_s3`) unless there is a real swing (amplitude over 0.35 rad: then `HY_RopeSwing_s2`, whose legs-forward loop flung the body out almost flat even in a still hang; the generated rope climb clip collapses the hips). Open: sliding down fast, the loose end of the rope can curl up round the legs, sprint + forward / back pump the swing (gentle: 1.0 rad limit, damped); the pole climb on a thin rope uses the pole clip for the same reason. The body fit follows the clip's average pose (fast for 45 frames, then 8 % a frame): following its cyclic shoulder motion made the body bob by half a metre. Lab: `--swing-check [--rope-length=8 [--rope-ground]]` and `--swing-check --swing-climb` (`SWING_CLIMB_CHECK`: 2 m of rope up in 1.8 s, hardly any swing, back down, let go) measures the wrists against the rope (<= 0.25 m) and the rope against the body (>= 0.28 m); the pole climb places them too (`_grip_pole`: one wrist above the other on the pole's surface facing the body, the body fitted sideways to the posed shoulders by `_fit_pole`; `--pole-check` measures the wrists against the pole: 0.08 m on the pole, 0.24 m on the thin rope).
- **The rope as a Jolt chain (task 109):** `ClimbRopeSwing` (`use_bodies`, default) builds the rope from Jolt rigid bodies: a static anchor, `length / segment_length` (0.4 m) capsule `RigidBody3D`s (0.15 kg, damped), a `PinJoint3D` at the top of each. They are on collision layer 20 (`ROPE_LAYER`) and meet the world (layer 1), not the player: a rope in the capsule's way would block and jam the body, so the body pushes the segments aside instead (`_push_by`: a force out of the capsule, up to 90 m/s^2, none on the segments the hands hold). While the climb swings on it, a kinematic `AnimatableBody3D` is joined (`PinJoint3D`) to the segment at the hands and moved with them every frame: the engine's solver drags the chain. The joint holds the segment's own axis nearest the hands and the hand body slides onto the hands over 0.35 s (the hands first touch the rope up to a metre from where its segment is; a joint held there left the rope's line 0.3-0.5 m from the wrists). Two traps: a kinematic body must be given its position BEFORE it enters the scene (set afterwards, Jolt still has it at the origin when a joint takes its anchor from it: the rope was thrown 25 m), and a push must be a force scaled by depth, not an impulse (the player standing on the rope's line gave each segment 4.6 m/s a frame). The drawn tube and the nearest-point search stay native (`ClimbRopeSimNative.set_positions` / `tube` / `nearest`); `use_bodies = false` is the old C++ verlet chain. Lab limits for the physical rope: wrist to rope 0.35 m, rope to body 0.25 m.
- **Review pass (task 109, 2026-12-12): seven read-only review agents, one per feature, found and these fixed:** the rope unpins on every way a swing can end (`_release_swing`, also `release()` / `_finish`) and a new swing starts from nothing; cover and slide stand up on `_finish`; the beam clips hand the body back only on the floor (in the air the locomotion's own jump clip is the one playing); `PlayerBalance.reset()` (walk speeds back, no pivot, no flail) when another state has the body or the climb is switched off; the cover peek (`aim`) is off while a firearm is out (the weapon uses the key); `climb_exit_blend_time` is reset whenever the exit window is armed (a slide's 0.7 s blend leaked into later exits); a pole's top is lowered only after three failed probes in a row (one missed look at a collar threw the player off); a freed hold under a hand no longer teleports the body to the world origin (the hand takes the other hold, with both gone the wall lets go); the swing pump follows the facing direction; the swing grab uses the real distance (min 1.2 m); null guards in the native hang, shuffle and feet classes (`ERR_FAIL_COND`: a script error, not a crash); `clear_motion` clears the hint, the slip and the lifts; the rope's physics bodies sleep when untouched and its joint swap is immediate; `GvhmrPack.options_of` / `source_path` are shared by the game and the character editor and the first (measuring) retarget runs only when a speed is asked for (it doubled the load time). Playground: the cover wall no longer overlaps the ledge wall, the bars moved clear of the rope's swing, the tall wall is 3 m (the climb catches up to 3.2 m), the tower stands at the pool's edge, and 0.375 m steps lead out of the pool (`--pool-check` climbs out). Labs: balance labs exit non-zero on FAIL, the push check counts only the push's own wobble and that it started on the beam, the slide lab asserts the pelvis-turn limits, `--swing-climb` alone runs, the wrist check is statistical (over 0.35 m in under 5 % of frames, never over 0.6 m).
- **More GDScript moved to native (task 109):** `ClimbBalanceNative` (the beam probes `is_narrow` / `pushing_off` and the arms' targets), `ClimbOverheadNative` (the nearest zipline / bar finder, the body fit under posed shoulders for line and pole, the wrist targets), `GvhmrClipOpsNative` (the pack's per-key clip edits: damp, lock, yaw, reverse, trend, speed, travel scale). The scripts keep only the wiring; the climb falls back to no climb without the library. Gate: every lab (zip, bar, swing, pole, rope, slide, ledge, cover, balance, beam turn / push, pool, gvhmr library) passes with the same numbers. Still script by design: node and mesh construction, `hand_hold_ik_modifier.gd` orchestration (already native-assisted), `ledge_hand_modifier.gd` bone maths (next candidate).
- **Slide: the mesh stays with the capsule (task 109):** the slide clip (`HY_SlideLow_s2`, fallback `HY_SlideFeet_s0`) travelled on its own while the capsule moves by the slide's velocity, so the mesh ran 2-3 m ahead of / behind the capsule (10 m with the clip not in place at all) and snapped back when the slide ended. `make_clip_in_place` only removes the straight line from the clip's first key to its last, and a slide's travel is a decelerating curve, so a catalog option `lock_xz` (`GvhmrPack._lock_hips_horizontal`) now pins the pelvis horizontally to the skeleton's rest place over the whole clip (its height and posture stay); both slide clips have it (and `in_place`), the installer sets it (`LOCK_XZ`). The clip also lay with its feet about 70 degrees to one side of the way it travels (the player faced the slide direction, the body lay across it: "it faces right while moving forward"), so a catalog option `yaw` (`GvhmrPack._yaw_hips`, degrees about the vertical on the pelvis rotation, 70 for `HY_SlideLow_*`, installer `YAW`) turns the clip to face the way it moves; the lab's `feet_off` (the angle of the feet-first direction to the slide direction, 4 degrees now) checks it. The blends: the run goes into the slide clip over `SLIDE_BLEND_IN` 0.35 s (it was 0.1: the pelvis turned 24.9 degrees in one frame) with the clip at normal speed (was 1.4x), and the locomotion takes the body back over `SLIDE_BLEND_OUT` 0.7 s through `PlayerBody.climb_exit_blend_time` (a per-exit blend for the clips started in the exit window, back to the default 0.3 s after it; was the fixed 0.3 s); the lab's `hips_into` / `hips_out` (the pelvis's biggest turn in one frame into and out of the slide) went 24.9 -> 6.6 and 5.4 -> 2.9 degrees. Lab: `--slide-check` measures the hips against the capsule during the slide (`mesh_gap`, 0.06 m now, was 10.03 m; limit 0.7 m).
- **Ledge walk (task 109):** the cover state with a narrow ledge under it: crouch beside a wall while `PlayerBalance.balancing` takes `COVER` as a ledge walk (`_cover_ledge`): the body stays standing, keeps the distance it had from the wall (0.28-0.42 m, so the cover's pull does not push it off a narrow ledge), faces the wall, and the left / right keys shuffle it along it at 1.7 m/s (the sideways input is mirrored: facing the wall the body's right is the other way along it; stepping back is no way out, crouch / jump let go). The pose is the strafe locomotion; the generated `HY_LedgeWalkA_s3` clip is not used (it was made for a back-to-the-wall sidle). Lab: `climb_vault_lab -- --ledge-check` (`LEDGE_CHECK`: the balance reads the 0.7 m ledge, the walk starts standing, 3.4 m along it, never below the ledge, crouch lets go); the lab needs `climb._cooldown` set so the wall's top edge is not caught while it lands.
- **Edge catch on a beam (task 109):** `PlayerBalance` (`edge_catch_enabled`): while balancing, the keys pushing toward a side of the body where there is no ground just beside the feet (`_pushing_off`, `EDGE_PROBE` 0.28 m, along whichever body axis reads narrow) make the body fight for its balance: `wobble` rises (6/s), the arms flail (one up and back, the other down and forward, wider), and the walk speed collapses to 8 % while the push is held under `COMMIT_TIME` (0.5 s); a held push then commits and the body walks off and falls, a short one is caught and `wobble` dies away (2.5/s). The player's own ledge safety (`_clamp_direction_to_ledge`) only holds back drops taller than `ledge_short_fall_height`, so a 1 m beam never triggered it: this is the balance's own catch. Lab: `climb_balance_lab -- --balance-check --beam-push` (held 1.5 s: wobble 1.0, arms flail, falls) and `--beam-push --short` (0.3 s: caught, stays at y 1.0). The generated `HY_BeamWobble_s3` / `HY_StumbleCatch_s2` clips are not used (the flail is the arm IK targets).
- **Cover peek (task 109):** the `aim` key held in cover (not on a ledge walk) stands the body up out of its crouch (`_cover_peeking`, `cover_peeks`: it sees over the low wall, as the cover shooters do) and letting go ducks it back; the cover's own pull keeps it at the wall meanwhile. No clip (the standing and crouched locomotion do it; the generated `HY_CoverPeek_s1` was never tried on the character). Lab: the cover check holds aim for 14 frames after the slide and checks stand-up and duck-down.
- **Generated clips on a wall of holds (task 109):** `PlayerClimb._wall_animate`: in the `WALL` state the generated `HY_WallUpA_s0` plays while the stick asks up, the reversed `HY_WallDownR_s1` while it asks down (`wall_clips_enabled`), nothing while it is still; the hands and feet stay on their holds by IK. Recorded on the hold wall: hands up, the legs stepping in a wide frog-like squat, the body rising between the holds. The wall and ladder labs print the same results (the feet fit moves in the third decimal: 0.109 -> 0.111, 0.619 -> 0.598). The generated shimmy clips are still not played (the hand-first shimmy cycle moves the hands itself).
- **Generated beam clips (task 109):** `PlayerClimb.balance_animate` (called by `Player` right after its `body.update_motion`, so the locomotion's clip is played over): while `PlayerBalance.balancing` (not wobbling, not pivoting) `HY_BeamWalk_s2` plays while the body moves and `HY_BeamIdle_s3` while it stands (`beam_clips_enabled`); when the beam is over the exit blend is set and `unarmed_idle` is played so the locomotion takes the body back. Recorded: a careful step along the beam, arms out (the arm IK), then the normal walk on the platform. Labs: balance, beam turn and push checks print the same results; the full set matches the baseline apart from the wall / ladder foot-fit decimals the wall clips moved.
- **The general playground (2026-12-12): the one scene to play with everything** is `tests/manual/playground/general_playground.tscn` (the old Foot IK v2 lab, renamed; its checks, flags and scripts are unchanged, only the path: `scripts/check_foot_ik_v2.sh` and the others use it). The foot IK ramps and stairs, the ragdoll area (pad at x 3, z 9) and the old climbing course (z 15..42) are in the lab as before. **Two areas on one ground:** the lab floor (340 x 240 m, z -120..120) is the FOOT IK AREA (ramps and stairs, the ragdoll area, the stun / dummy / hit stations); the CLIMB AREA starts where it ends (z 120) and goes on south, so you can walk from one to the other; big signs name them. **The climb section** (`general_playground_climb.gd`, a child node; windowed, and headless only for its own flags) builds `ClimbCourse` (`tests/manual/climb/climb_course.gd`) at (0, 0, 150) and the ledge course (`foot_ik_v2_lab_climb.gd`: 2.5 m ledge, 4 m tower, 6 m hold wall, 0.3 m beam, z 19..44 south of the stations) in the climb area: stations from west (x = -24) to east, each with a sign: 1 wall of holds, 2 rope swing, 3 monkey bars, 4 beam, 5 ledge walk, 6 cover, 7 zipline, 8 pole and rope, 9 a tall ledge, 10 pool and diving tower (x 62..78). **Teleports:** the green pad `CLIMB COURSE >>` in the main area (x -3, z 9) takes the character there; at the course's start a row of pads (z 16 of the course) goes to each station (arrives 6 m south of it, looking north) and one goes back. The section also gives the player the climb, the generated idle (`--old-idle` keeps the imported one) and an HUD line with fps, ms, draw calls and primitives. Flags: `-- --climb-start` (start in the course), `--smoke` (teleports to the climb area, 90 frames, `PLAYGROUND_OK`), `--pool-check` (`POOL_CHECK`), `--idle-check` (`IDLE_GAME_CHECK`), `--perf` (frame costs). The mouse is captured as in the game. On the double engine the tressfx extension must be renamed to `.off` first (see "Double engine crash is tressfx"). The separate climb playground scene is gone.
- **The playground's pool (task 109):** station 10 at x 62..78 of the course: a 16 x 16 m basin 3 m deep cut into a 4 m thick floor, translucent water to y = -0.3, a 2.5 m diving tower beside it (catch its edge, walk off: the ledge safety holds the body half a second before it commits to the drop). The swimming is the world's own (`WorldSwim`: over 1 m deep it floats with the feet 1.2 m under the surface, jump rises, crouch dives, the swim clips play) through `ClimbPlaygroundPool` (a `WorldSwim` whose water stands at `surface` inside `area` only). `WorldSwim.update` now clears the player's recorded fall speed while swimming, or touching the bottom after a dive from the tower counted as a hard landing. `general_playground -- --pool-check` (`POOL_CHECK`): walks in and floats at y -1.54, dives to the floor (-3.0), rises, drops in from the tower: swimming, no hard landing.

- **The slip clip, measured across seeds (task 109):** the first wiring of `HY_SlipOneHand_s0` pulled the held hand 3.7 cm off its hold in one lab run but 18.6 cm in another (a hard catch changes the random draws): the lab has `--seed=N`. Locking the pelvis (`lock_hips`) alone gave 7.7-11.4 cm over five seeds; cutting the clip's swing to half (`damp` 0.5: every joint's rotation halfway from its first pose) with the pelvis locked gives 0-4 cm over the same five (3, 5, 8, 11, 21), under the 10 cm the lab enforces. Catalog entry flags added to `GvhmrPack`: `lock_hips`, `damp` (both set by `install_pack.py`: `lock_hips` for the hang and slip clips played over the hang's IK).

## H3 from a start image, and calibrating a procedural pose against a reference (2026-12-15)
- **H3 (MiniMax) clip that starts from a given image, headless** (no h3-studio backend needed; the backend on port 8787 is only for the storyboard UI). The Ref2VA models take the image as a *reference*; for "this is the first frame" use the **FL2VA** model with `image_prompt_type: "S"` and `image_start: <png>`. Settings JSON (copy one from `E:/repo/h3-studio/backend/outputs/*.json` for the shape): `model_type: "minimax_h3_fl2va_pruned_pdd"`, `num_inference_steps: 8`, `guidance_phases: 1`, `flow_shift: 12`, `sample_solver: "euler"`, `audio_prompt_type: "VV"`, `override_profile: 5`, `override_attention: "sol"`, `resolution: "1280x704"`. Run it from the v17 tree with WanGP's venv: `cd E:/repo/wan2gp-v17 && E:/repo/wan2.1gp/.venv/Scripts/python.exe wgp.py --process SETTINGS.json --output-dir OUT` (run in the background; a first FL2VA run may download the FL2VA module and its 8-step LoRA, the ckpts folder only holds the Ref2VA PDD files).
- **Gotchas:** `video_length` and `sliding_window_size` must be at least 124 ("Sliding Window Size must be at least 124"; 129 works). Crop letterbox bars off a screenshot first (a 640x480 frame with 60 px black bars: crop to 640x360, resize 1280x720). The prompt uses the three fields `integrated_multimodal_description`, `overall_soundscape`, `non_diegetic_music`; describe the pose "already in it from the first frame, holds it for the whole clip", only the breathing and a tiny weight shift move, camera locked off. Prompts with a mannequin character and a plain light-grey studio read best for GVHMR afterwards.
- **From the clip to numbers** (how the procedural crouch was matched to the "Luke Evans" GIF, instead of judging by eye): run the video through GVHMR (`E:/repo/gvhmr_win/.venv/Scripts/gvhmr.exe demo VIDEO -s -o OUT`, then `E:/repo/gvhmr/extract_motion.py` and `tools/gvhmr/smplx_motion_to_json.py`), put the motion on our own rig by loading the JSON in the viewer (`tests/manual/animation/hy_clip_viewer.tscn -- only=NAME extra=Name=path.json`) and measure both clips with the same code: `-- only=A measure=A,B pose` (`hy_clip_measure.gd`; knee flexion, torso lean, thigh angles, feet apart, hips and shoulders over the ankles). `tools/gvhmr/pose_summary.py clip.json --frames A:B` gives the same numbers straight from the SMPL-X JSON. Tune the numbers in `ProceduralWalkNative::crouch_profile` (styles `tactical`, `low`, `rest`, `lunge`) until the table matches; hands on the legs use `hy_hand_ik.gd` / `hy_hand_orient.gd` (lab only). The viewer's `views=yaw:pitch,... shotdir=DIR` option saves one still per angle.
- **Imported crouch clips float**: `Crouch_Idle`, `Crouch_Idle2` and `Crouch_Walk` hold the lower toe 6 to 22 cm above the floor, `Crouch_Idle_Kneel_H3` sinks a toe up to 7 cm (measured with `hy_clip_measure.gd`); only `Crouch_Idle_Tactical_H3` is within 4 cm. A per-frame hip grounding op would fix it (not built yet).

## H3 video generation: what we learned in the 2026-12-15 session (models, speed, prompts, scripts)
- **Which model h3-studio really uses.** A clip with a first or last frame goes to FL2VA (`minimax_h3_fl2va_pruned_pdd`); a clip with no image goes to **Ref2VA** (`minimax_h3_ref2va_pruned_pdd`) wrapped in the old `subject_definitions / retention_analysis` scaffold, so a free-text `shot_prompt` ends up inside `detailed_description` and `overall_soundscape` / `non_diegetic_music` stay empty. The official MiniMax format (T2VA / I2VA / FL2VA) is three fields: `integrated_multimodal_description: [Shot 1] Live-action, cinematic, ...` (style first, camera as type + amplitude + speed, e.g. "Tracking Shot", "The camera trucks right with small amplitude at slow speed"), `overall_soundscape:` (1-4 sentences) and `non_diegetic_music:` (or `N/A`). Guides: `E:/repo/h3-studio/AGENTS.md` (sections "H3 storyboarding & performance", "H3 prompt background", frame-count table) and MiniMax's `skills/h3-prompt-writing/references/base-en.txt` (https://github.com/MiniMax-AI/MiniMax-H3/tree/main/skills/h3-prompt-writing). Rules that matter here: one beat per shot; 124 frames (5.17 s) = one static action, **158 = action + one camera move**, 209 = action, reaction, settle; frame counts are on the 17k+5 grid; the last 1.2-1.7 s can degrade, leave a tail; do not name things that must not appear; give every move one direction and size.
- **Run a prompt in the official format outside h3-studio:** WanGP direct, `cd E:/repo/wan2gp-v17 && E:/repo/wan2.1gp/.venv/Scripts/python.exe wgp.py --process SETTINGS.json --output-dir OUT` (settings = the first-frame JSON of the section above, `model_type: "minimax_h3_ref2va_pruned_pdd"`, no `image_start`; copying a JSON from `h3-studio/backend/outputs` fails with "Unknown setting: output_role", start from the minimal one). Or ComfyUI with `comfy.build_hyperflow_graph(params, [])` (14B).
- **HyperFlow Flash 14B (ComfyUI) from a first frame.** Start ComfyUI headless (`E:/repo/ComfyUI_windows_portable`: `python_embeded/python.exe -s ComfyUI/main.py --windows-standalone-build --port 8188 --reserve-vram 5 --disable-assets`), import `backend.comfy` from `E:/repo/h3-studio`, `_fit_image` + `_upload_image` the frame, `build_hyperflow_graph({"prompt","width":1280,"height":704,"length":141,"seed","frames":["first"],"output_prefix"}, [uploaded_name])`, POST `/prompt`, poll `/history`, download via `/view`. Free memory with POST `/free` (the reply is not JSON). The first frames came from Qwen-Image 2.1 in the same ComfyUI (`comfy.build_graph`, "wide" 1344x768). Stop the ComfyUI that I started by its port (`Get-NetTCPConnection -LocalPort 8188`), never by image name.
- **Speed and VRAM (same 158-frame Walk_Backward prompt, 1280x704, RTX 23 GB):** 20B WanGP direct 196 s; 14B HyperFlow 387 s including a cold ComfyUI start; 14B peak VRAM 19-21 GB (it nearly fills the card; text encoder Qwen3-VL 32B is the same size for both: `Qwen3-VL-32B-Instruct-layer50_quanto_bf16_int8` in WanGP, `qwen3vl_32b_minimax_h3_nvfp4_awq` in ComfyUI). h3-studio batch (20B, model warm, 124 frames): 166 s per clip. The 20B was the faster one here, despite the smaller 14B file (8.4 GB GGUF vs 22 GB). The two engines cannot share the GPU: stop h3-studio's backend before using ComfyUI and the other way round.
- **What H3 does and does not do (all verified on stills of the clips):** a fixed or following camera and "run, jump a gap, keep running" work (first frame of a man mid-stride, two platforms with a visible 3 m gap, 14B, 209 frames, camera static, high jump; the user approved it). A first frame of a crouch holds the pose and breathes (use the same image as first AND last frame for a loop). **Walking backwards never works from text** (three tries, both models, official format and a plain one): it generates a forward walk and a loft with windows instead of the grey studio. A fourth try with only `A man walking backwards.` (20B, 158 frames, 180 s) invented a whole film scene (man in a hat and overcoat on a suburban street, hand on his chest) and still did not retreat clearly: a bare prompt gives no control over the character or the set. Make it with ffmpeg: generate a `Walk` and `ffmpeg -i in.mp4 -vf reverse -an out.mp4`. Wall poses must say he FACES the wall (chest and face toward it) and the camera must be at his side or behind him, never in front (the first clips had him grabbing the wall backwards). A treadmill is not wanted; locomotion clips use a tracking camera that follows him.
- **Overnight batch:** `tools/gvhmr/h3_batch_generate.py` (17 poses x 10 variants, rounds so every pose gets clips early, resumable, restarts the backend, output `E:/repo/gvhmr_work/videos/h3_batch/<Pose>/<Pose>_NN.mp4` + `manifest.json`; wall poses regenerated into place, old ones in `_rejected_wall_facing_wrong`). It was stopped at 25 of 170 clips at the user's request; ~3 min per clip, so about 8.5 h for all. Only start it when the user says so, and do not leave other GPU work running.
- **Downloads:** WanGP's own downloader (huggingface_hub with xet) stalled at 0 B/s on `minimax_h3_video_vae_qkv_split_int8_convrot.safetensors`; a plain `curl -L -C -` into `E:/repo/wan2.1gp/ckpts/minimax_h3/` ran at ~3-5 MB/s. **LTX 2.5 (downloading 2026-12-15, the user approved it):** variant chosen for the RTX 4090 (24 GB, Ada: no NVFP4 acceleration, that is RTX 50xx only) with 64 GB RAM: Distilled **INT8 ConvRot** (18.15 GB) + Gemma4 12B int8 (12 GB) + int8 connectors + VAEs and upscalers, about 38 GB total, into `E:/repo/wan2.1gp/ckpts/` (WanGP model `ltx2_25_22B_distilled`; BF16 is 35 GB + 22 GB Gemma bf16, too much RAM; NVFP4 13.7 GB is slower on a 4090). Tool: `tools/hf_download/hf_resumable.py tools/hf_download/ltx25_int8.json` (8 parallel range requests, sha256 check at the end; `--status`, `--pause` (writes `<dest>/.hf_pause`, a running download stops after its current chunks), run it again to resume; killing it is safe too). Gotcha: an earlier `hfdl.py` kept running in the background after a cancelled tool call and downloaded for over an hour; check `Get-CimInstance Win32_Process` for orphans before assuming a cancelled command did nothing.
- **Disk cleanup done (2026-12-15):** HiDream (28 LoRAs, `clip_g/l_hidream`) and the Flux VAE `ae.safetensors` were deleted from ComfyUI (about 20 GB). Left alone on purpose: `flux2_vae.safetensors` (Ideogram 4.6 uses it) and `Ideogram4_6_Transformer_int8_convrot.safetensors` in `E:/repo/wan2.1gp/ckpts`; the generic encoders `t5xxl*`, `llama_3.1_8b`, `clip_l` (about 27 GB) are candidates if the user asks.
- **H3 video to animation in the viewer (2026-12-15):** `tools/gvhmr/video_to_json.py VIDEO --name N --category "15 dec"` runs GVHMR (static camera) and writes `E:/repo/gvhmr_work/converted/<category>/N.json`; `hy_clip_viewer.tscn` lists every such folder under Imported > <category> (shown in place and looped; the catalog pack is not touched). Every converted clip gets the leg correction by default (`legs=0` shows GVHMR's own legs; the first idle was compared against an `N_trim` copy before this became the default): GVHMR's thighs go out and the shins come back in (an arch "( )" from the front/back, the person in the video has straight legs, measured: thigh out 12 deg, right knee "flexion" 15 deg of which about 12 is that frontal bow), so `_trim_stance` turns both bones of each leg to the hip-to-ankle line (less 3 deg, `trim=` option) and keeps each foot's orientation: feet apart 0.40 -> 0.29 leg lengths (GVHMR 0.29), right knee 15.5 -> 3.9 deg. The joint angles themselves transfer exactly to our rig; what differs is the body (our hips are 0.25 leg wide vs 0.15 for SMPL-X, legs longer), so a clip can look wider than the video even when GVHMR is right (check GVHMR's own `*_3_incam_global_horiz.mp4` overlay first, then `tools/gvhmr/pose_summary.py` against `measure=... pose`).
- **Facing in the viewer:** a clip made from a video has whatever heading the video had (the 15 dec idle came out facing -x in skeleton space, 96 degrees off), so `hy_clip_viewer.gd` `_face_front` turns every clip with a `json_path` (converted folders and `extra=`) about the vertical so the pelvis' mean heading is the rig's forward (+z in skeleton space, what `left x up` gives); the default orbit camera (yaw 0.6 rad) then sees all of them from the front. Pack clips and the procedural ones already faced +z. The "Raw skeleton" checkbox draws the source json as it is, with its own heading.
- **Arms that do not go through the body (2026-12-15): `ArmClearance`**, native (`native/planet_crust/src/arm_clearance_native.{h,cpp}`), a SkeletonModifier3D that `HumanAvatar.build` adds to every avatar's skeleton (like `KneeCorrective`). After the clip it tests probes on each arm (upper arm middle, elbow, forearm middle, wrist, hand, fingertips) against capsules of the body (pelvis, both thighs and shins, lower torso; the torso only for the forearm and below) and turns the arm's bones the minimum to get them out (a least-squares rotation per bone, hand to shoulder, 5 passes; limits 45 / 25 / 35 degrees for arm / forearm / hand), as a rotation in each bone's own frame: attacks at once, releases at `release_rate` (10/s). Sizes scale with the rig's leg length; `body_scale` (0.92), `arm_scale` (0.7) and `clearance` (6 mm) are the tuning knobs (the first values, 1.0 / 1.0 / 15 mm, opened a walk's arms visibly because the capsules were fatter than the mesh); `influence` blends it. Viewer: the "Arm clearance" checkbox, and options `armclear=0` (off), `armbody=`, `armarm=`, `armmargin=`; `measure=A,B` prints `ARMCLEAR <clip>: deepest point inside the body N cm, biggest correction N deg`. Measured with the tight defaults: Idle_Relaxed 3.4 cm / 22 deg, Walk_Forward 3.8 cm / 16 deg, Walk_00 2.4 cm / 14 deg, Idle_Stand_00 0.7 cm / 3 deg, Crouch_Idle_Tactical_H3 0 cm. It runs in the order modifiers were added: modifiers a player adds after the avatar (hand IK for held items, the foot IK) run after it, move it last with `skeleton.move_child` if one of them should be corrected too. The lab-only `tests/manual/animation/hy_hand_ik.gd` / `hy_hand_orient.gd` (crouch with forearms on the knees) pose hands on purpose and stay separate.
- **Kimodo does walk backward and strafe, video models do not (2026-12-15):** `kimodo_gen.exe "a lean fit athletic man walks backward at a steady pace, facing forward the whole time" --model Kimodo-SOMA-RP-v1.1 --duration 4 --seed N --output OUT/name --bvh --bvh_standard_tpose` `kimodo_gen` loads its OWN text encoder (LLM2Vec, ~17 GB of VRAM, ~1 to 3 min per call); do NOT start `kimodo_textencoder.exe` alongside: every log of 2026-12-15 says "Text encoder service is unreachable, falling back to the local LLM2Vec encoder", so the server was never used and two copies of the encoder filled the 24 GB card (a generation sat at 0 % for 27 minutes; closing the viewer freed it, but the second encoder was the cause). Env `HF_HUB_OFFLINE=1 TRANSFORMERS_OFFLINE=1`. **Reproducible:** the same model, prompt, `--duration`, `--seed` (default steps 100, transition frames 5) gives a bit-identical npz (regenerated `walk_backward_s1`: difference 0). The picks' parameters are in `E:/repo/gvhmr_work/converted/Kimodo picks/generation.json`. Measured on the hips line (`tools/climb_anims/kimodo_direction_check.py`, 2 seeds each): walk forward +1.1 to +1.3 m/s, walk BACKWARD -1.0 and -1.5 m/s (turned only 4 and 5 degrees), strafe left 1.2 to 1.3 m/s to his left with a 0.3 to 0.4 m/s backward drift, strafe right 1.3 to 1.8 m/s to his right but diagonal (0.7 m/s backward). `global_root_heading` in the npz is NOT the facing (using it gave nonsense). The clips are in `E:/repo/kimodo/generated/direction_test`; HY-Motion was not run on the same four prompts yet. Kimodo takes constraints (root path, keyframes) that could fix the strafe drift. Weights: the SOMA models are reported as commercial-use under the NVIDIA Open Model License (model cards, not the licence text: read it), the SMPL-X one is research only.
- **Viewer options added for recordings:** `clip=Name` (opens on it), `spin=deg/s` (the camera turns), `legs=0` (a converted clip with the source's own legs), `inplace=0`, `loop=0`; Movie Maker: `godot --path . --write-movie out.avi --fixed-fps 30 --quit-after 600 res://tests/manual/animation/hy_clip_viewer.tscn --windowed --resolution 960x720 -- clip=NAME spin=18`, then ffmpeg to mp4. Known gap: a clip with travel (`inplace=0 loop=0`) still plays near the origin in the viewer, so the travel of a walk is not visible there; trust the numbers.
- **See a Kimodo clip's travel on a fixed camera:** `python tools/climb_anims/render_direction_npz.py OUT.mp4 A.npz [B.npz C.npz D.npz]` (matplotlib stick figure, metre grid, red hips trail, blue start facing; 2x2 for up to four clips; the SOMA npz leaves out the BVH Root joint, so BVH joint k is npz k-1). Blender cannot render a bare armature and the SOMA fbx is in centimetres, so the Blender route (`render_clip.py`, which also orbits the hips) does not show the travel. Videos of the 2026-12-15 test: `kimodo_directions_s1.mp4` and `_s2.mp4` (in the session scratchpad; regenerate from `E:/repo/kimodo/generated/direction_test`).
- **Kimodo picks (2026-12-15):** the user chose `walk_forward_s1`, `walk_backward_s1` and `strafe_left_s1` from `E:/repo/kimodo/generated/direction_test` (strafe right drifts diagonally back: not picked, a mirror of the left one would be the clean way). They are in `E:/repo/gvhmr_work/converted/Kimodo picks/` as `Kimodo_Walk_Forward/Walk_Backward/Strafe_Left.json` (made with `tools/climb_anims/soma_bvh_to_json.py`), so the viewer lists them under Imported > "Kimodo picks"; categories starting with "Kimodo" skip the GVHMR leg-arch correction.
- **ArmClearance, second round (2026-12-15):** the first version estimated the fingertip as a straight extension of the hand, but the fingers are curled, so a Kimodo strafe still put the hand through the trousers. It now probes the real end bone of each finger (`mixamorig_*Hand{Thumb,Index,Middle,Ring,Pinky}4`) and the pelvis capsule is pushed 2 cm back (the body mesh reaches ~10.7 cm behind the hips bone). New objective check, `hy_clip_viewer.tscn -- only=NAME meshclip=NAME [armclear=0]`: skins the REAL body, underwear and trousers meshes every 0.1 s and prints the worst signed gap (negative = inside) of the wrist, hand middle and each fingertip against each mesh (the capsules alone misjudged it; the capsule numbers `ARMCLEAR ... still inside after the correction` only say the arm is clear of its own capsules). Results on `Kimodo_Strafe_Left`: clearance off, hand middle -2.1 cm into the trousers at 0.6 s; on, worst gap +1.6 cm. Idle_Relaxed: -2.1 cm -> -0.2 cm; Walk_Forward +0.5 -> +1.6 cm; Walk_00 +0.8 -> +3.5 cm.
- **Kimodo's walk swings the arms about twice a normal walk (2026-12-15):** `tools/gvhmr/arm_swing.py CLIP.json ...` measures it (wrist against its own shoulder along the walking direction, peak to peak): Kimodo `walk_forward_s1` 49 / 43 cm, the catalog `Walk_Forward` / `Walk_Confident` 30 / 16 and 32 / 19, H3 `Walk_00` 20 / 16. Asking for a "casual walk with a small arm swing" or "arms barely swinging" (6 variants, 3 seeds) did NOT reduce it (37 to 74 cm). `tools/gvhmr/damp_arm_swing.py IN OUT --factor F --joints shoulder,elbow,collar` pulls each arm joint toward its own mean rotation over the clip (rhythm kept, amplitude smaller; the collar matters, with shoulder and elbow alone 0.4 only got 60 -> 42 cm): factor 0.5 gives 30 / 27 cm (`Kimodo_Walk_Forward_Casual`), 0.35 gives 24 / 22 cm (`Kimodo_Walk_Forward_Calm`), both in `Kimodo picks`.
- **Masculine regeneration (2026-12-15):** the user asked for "masculine" in every Kimodo prompt and for the forward walks to be redone. Forward walks (8 runs, 2 prompts x 4 seeds): seed 2 is the calm one for both prompts (arm swing 33 / 31 and 37 / 34 cm), seeds 1, 3, 4 swing 50 to 67 cm: `Kimodo_Walk_Forward_Masc_F` ("a strong masculine man walks forward casually with a relaxed confident stride") and `_Masc_E` ("a masculine athletic man walks forward casually"). Backward ("a masculine athletic man walks backward at a steady pace, facing forward the whole time", seed 1: -1.03 m/s, turned 3 deg) and strafe left (seed 1: 1.00 m/s to his left, 0.17 backward drift) regenerated the same way, the right strafe is the mirror again; the earlier non-masculine ones are in `Kimodo picks/_discarded_not_masculine`, the old forward walks in `_discarded_walk_forward`. Real-mesh check: no hand gap below +3.3 cm even with the arm clearance off.

## Athletic locomotion set and pose search / motion matching (2026-12-17, nothing committed)

The viewer, loop and arm / thumb clearance refinement that followed (and the open decisions) is in `AGENT_TASKS/112_kimodo_athletic_animation_refinement.md`: read it before touching these clips.

The user went AFK with the goal: build the whole locomotion set (walk, run, jump, hang, crouch ...) in an athletic / parkour style, use Kimodo's docs to avoid odd poses, then see if a pose search like Unreal's is feasible (the engine source is at `E:/repo/UnrealEngine/Engine/Plugins/Animation/PoseSearch`; it was read for the idea only, the code here is written from scratch: Epic's licence is not ours to copy).

- **What Kimodo's docs say** (`E:/repo/kimodo/docs/source/key_concepts/limitations.md`, `constraints.md`): prompts start "A person ..." (we use "A masculine athletic man ..."), one or two behaviours per prompt, each prompt self-contained in a multi-prompt sequence; max 10 s per prompt; **constraints steer the motion: a dense `root2d` path (the ground-plane path of the root, `[x, z]` in metres, frame 0 at the origin, +z forward, +x the character's LEFT) fixes the speed and the direction exactly.** That is the answer to the strafe drift and to jogs that all came out at 2 m/s: with a path the walk is 1.30 m/s, the jog 2.5, the run 3.96, the sprint 5.95, a side-step 1.2 or 2.1 m/s, backward 1.00, with 0.0 to 0.3 m/s of drift. Arcs (a circle path) make the body turn 110 to 170 degrees in 5 s. Post-processing (foot skate cleanup) is on by default.
- **A sequence in ONE generation does not work** (idle, forward, idle, backward, idle, left, idle, right): the idles keep moving (up to 0.4 m/s of drift), the strafes inherit the previous motion (lateral speeds 0.1 to 1.9 m/s between seeds). One action per generation with a path constraint is the reliable way. A text-only "jog / run / sprint" are all about 2 m/s: only the constraint separates them.
- **`tools/climb_anims/kimodo_batch.py jobs.json OUT_DIR`** runs many generations in ONE process (the model and the text encoder load once, about 2 min; each job then takes 7 to 16 s for 3 samples). Run it with `E:/repo/kimodo/.venv/Scripts/python.exe -I`, close the viewer first (the card), never start `kimodo_textencoder.exe` with it. Job lists used: `E:/repo/kimodo/generated/athletic/jobs.json` (text only: 20 actions), `jobs2.json` (22 with `p_*.json` path constraints), `jobs3.json` (accelerations, decelerations, sharp cuts). Outputs `<job>_s00..s02.{npz,bvh}` and `<job>.json` (how to reproduce it) in `E:/repo/kimodo/generated/athletic`; their json conversions (the old absolute pelvis height) are in `E:/repo/gvhmr_work/kimodo_athletic/raw` (kept out of the viewer's folder on purpose: 126 clips). Seed 2, 100 steps, 5 transition frames.
- **Every Kimodo json converted by `soma_bvh_to_json.py` floated 1 m in the viewer** (found when the pose search lab put the hips at y 1.97): the converter writes the pelvis' ABSOLUTE position in `transl` but `SmplxJsonSource` adds the pelvis rest joint (`rest[0]`, (0,1,0) for SOMA), the SMPL-X convention. The viewer's `measure=` said "lower toe height from 102 to 104 cm"; after `tools/gvhmr/rebase_pelvis_height.py IN.json` it says 2.6 to 4.7 cm. The six clips in `Kimodo picks` were rebased (originals in `_before_height`); the converter itself and the committed climb pack were NOT changed (they are tuned with the old numbers and lock or flatten the hips). New Kimodo clips go through `make_pose_search_db.py`, which rebases them.
- **Weak spots of Kimodo for parkour:** `vault` is a run jump with the legs tucked (no hand on anything), `roll` is a run with a crouch (the body never goes horizontal), `slide` drops the hips only 0.2 m, `climb_wall` climbs 2 m on thin air (nothing to hold), `hang_shimmy` does not move sideways. Run jumps (hips up to 1.5 to 2.0 m) and the standing jump (hips +0.4 m) are good. Roll and slide are NOT in the pose search database; the climbs stay with the climb pack (`AGENT_TASKS/109`).
- **`tools/gvhmr/kimodo_arm_fix.py IN OUT --wrist -5 --upper 17 --fore 14 [--only-if-over]`**: the wrist flexion (Kimodo's walks hold the hand dropped at -40 to -57 degrees; imported walks sit at +5 .. -10) and the arm opening (upper arm and forearm angle from the vertical in the frontal plane), done by turning the shoulder / elbow about the forward axis. Needs only the json (rest pose inside).
- **`tools/climb_anims/make_pose_search_db.py --picks PICKS.json`**: from the raw generations to `E:/repo/gvhmr_work/converted/Kimodo athletic/` (curated clips `<Name>.json`, which the viewer lists under Imported; the manifest `_db/pose_search_db.json`: name, file, loop, tags, cost bias). The picks of the run are in `Kimodo athletic/_db/picks.json` (name -> [job, seed, tags, loop, fix flags, bias]). All clips are non-looping (motion matching jumps before the end).

### The native pose search (`native/planet_crust/src/pose_search_native.{h,cpp}`)

- **`PoseSearchDatabase`** (RefCounted): `setup(skeleton, roles)` (roles = the humanoid map's Hips, LeftUpLeg, RightUpLeg, LeftFoot, RightFoot, LeftHand, RightHand), `add_clip(name, animation, loop, tags, cost_bias)`, `build()`. Per clip frame (30 fps) a 46-float feature row in the CHARACTER's frame (root = the hips' ground point, heading from the line of the thighs, forward = left x up): positions of both feet and hands + hips height; their velocities (relative to the body's travel); the root velocity; the root's position 0.3 s behind and 0.2, 0.4, 0.7, 1.1 s ahead; the heading change at those four. Five groups, each normalised by its own standard deviation, weights tuned in the lab: pose 0.4, pose velocity 0.6, velocity 2, trajectory 8, heading 1.2 (`set_group_weight`). `predict_trajectory(vel, wanted_vel, yaw, wanted_yaw, vel_halflife, yaw_halflife)` makes the wished trajectory from a stick (springs; the half-life 0.08 s is what tracks speed changes; 0.25 s lags a whole speed class). `search(clip, time, desired, tags, exclude_seconds)` is a brute-force scan (5400 rows: under 1 ms). Tags filter the clips like Unreal's choosers filter databases ("loco", "crouch", "jump" ...).
- **`MotionMatcher`** (RefCounted): `start(clip)`, `update(delta, desired)` advances the playing clip, searches every `search_interval` (0.1 s), jumps when a candidate costs `switch_margin` (40 %) less than the frame playing (credited `continue_bias` 0.15), cross-fades poses over `blend_time` (0.2 s, smoothstep), returns the clip's root motion in the character's frame (`root` Vector2 and `yaw`); `apply_pose(skeleton)` writes the blended pose with the clip's own travel and turn removed (the game moves the body with the returned root motion). A clip that ends is left 0.6 s ahead of its end; a clip whose tags are no longer wanted forces a search at once.
- **Lab `tests/manual/animation/pose_search_lab.tscn`** (script `.gd`): the human avatar driven by a scripted stick: `-- scenario=locomotion|directions|crouch|actions|all [db=PATH] [fast=1] [w_trajectory=8 w_pose=0.4 w_velocity=2 vhl=0.08 margin=0.4 interval=0.1 bias=0.15 blend=0.2] [debug=1]`. `fast=1` (works with `--headless`) runs it at 60 steps/s without drawing and prints `PSLAB` lines (per step: wanted and real speed and the clips used; switches; a planted-foot speed). Windowed: the camera follows (`yaw=`, `dist=`, `spin=`); record with `--write-movie out.avi --fixed-fps 30 --quit-after N`.
- **Result of the lab (49 clips, 7350 rows, build 2 s):** speed tracking over the locomotion scenario (stand, walk 1.3, jog 2.5, run 4, sprint 6, slow to a walk, stop, jog / run turning) is 0.054 m/s mean error with 47 switches in 30 s; the four directions (forward, strafe left / right, backward, diagonals) pick the right clip each and track 1.0 to 1.3 m/s within 0.05; crouch (idle, walk, back to standing) switches by tag. The data was the whole story: with only 7 text-only clips the matcher stayed one speed class behind (wanted 4, got 2.5) and could not slow down from a sprint; after the root-path-constrained clips (walks, jogs, runs, sprints at their real speeds, accelerations from standing, decelerations to a stop, sharp cuts, arcs) it follows the stick. The tuning (weights, half-life 0.08 s, margin 0.4) came from two grids of about 50 runs each on the scenarios; do not retune without data coverage first.
- **Known limits:** (1) planted-foot speed in the lab is 0.4 m/s on walks (the clips' own foot sliding plus root motion; no foot IK in the lab), so a game would add the existing foot IK on top; (2) a jump or a vault is chosen by tag (the game state), not by the stick: the same as Unreal, where a Chooser picks the database; (3) the blend is a pose cross-fade, not inertialization, so a jump between clips with different leg phases shows as a soft blend; (4) no mirroring (strafe right is the mirrored left, made offline); (5) no hang, climb or roll in the database: Kimodo cannot make them (see above), they stay with the climb pack; (6) the matcher is not wired into the player controller: it is a lab. The API is stable enough to wire: per frame `desired = db.predict_trajectory(velocity, wanted_velocity, yaw, wanted_yaw, 0.08)`, `r = matcher.update(delta, desired)`, move the body by `r.root` (character frame) and `r.yaw`, `matcher.apply_pose(skeleton)`.

### The locomotion controller and the whole set (2026-12-17, second round)

- **The set now includes the ledge and parkour clips of the project's own pack**, taken from `assets/animation/gvhmr_pack/json` through `picks.json` entries of the form `{"catalog": "HY_HangIdleA_s0", "tags": ["hang"]}` (the clip is retargeted with the catalog's own flags: in place, hips locked, flattened: exactly as the game plays it, so the game places the body): hang idle / look / swing / tired, shimmy left and right (`shimmy_left`, `shimmy_right`), enter the hang (`hang_enter`), let go (`hang_exit`), pull up and climb up a platform (`pullup`), ladder up / down, low and waist vaults (`vault`), roll (`roll`: a real forward roll), slide (`slide`: lying on the floor), hard landing (`land`), standing jumps (`jump`). 71 clips, 9300 rows. GVHMR's travel of the raw video clips is nonsense (a slide of 21 m/s, a landing of -11 m): never use the raw travel of those, use the catalog flags.
- **`systems/animation/motion_matching_controller.gd` (`MotionMatchingController`)**: the state machine around the matcher, reusable by any body: `setup(skeleton, humanoid_map)`, then every physics frame `update(delta, {move, gait, face, crouch, action, shimmy})`, then move the body by `position` and `yaw`. States: ground (tags `loco` or `crouch`; the stick's speed is gait x magnitude: walk 1.3, jog 2.5, run 4, sprint 6, crouch 1), action (jump, runjump, vault, roll, slide, land, ladder, pullup, letgo: the tag's clips only; the action lasts until the clip chosen by the matcher is 0.25 s from its end; in-place clips get a body speed from the game, e.g. slide 5 m/s), hang (`hang` clips, `shimmy_left/right` while the stick asks, 0.35 m/s sideways). `class_name` scripts are not seen by a command-line run until the editor has scanned them: scenes use `preload("res://systems/animation/motion_matching_controller.gd")`.
- **Playable course `tests/manual/animation/motion_matching_play.tscn`**: WASD (camera relative), Shift sprint, Alt walk, C crouch, Space jump (run jump when moving), F vault, R roll, X slide, E grab the ledge / pull up, Q let go, Z / V shimmy. `-- demo=1` plays a scripted 72 s run through all of it: `--write-movie out.avi --fixed-fps 30 --quit-after 2250` (it records at about a quarter of real time). A wall appears for the vault; the ledge wall (2.6 m) appears at the grab, the body is lifted by the hands' measured height and then to the top on the pull up (the game owns the body height; the clips are locked).
- **Not done:** it is a lab, not the player: `player.tscn` / `HumanoidActor` and the native free climbing are untouched on purpose (the user's own uncommitted work lives around them). Wiring it there means feeding the controller the actor's wished velocity, gait and action buttons, and letting `position` / `yaw` drive the CharacterBody instead of integrating root motion alone (collision, slopes, stairs). Foot IK (the existing suite) goes on top for the planted-foot skate. The ledge states here are triggered by a button, not by the ledge detection of the free-climbing system.

- **Wired into the real player, opt-in (2026-12-17):** `PLAYER_MOTION_MATCHING=1` in the environment makes `PlayerBody` (`actors/player/player_body.gd`, the hook is in `update_motion` just before it picks a locomotion clip) build `actors/player/player_motion_matching.gd` for the player's own body: the 71-clip database builds in about 3 s at start, then on the ground (not armed, no action animation, not airborne or landing) the matcher chooses the pose from the body's REAL velocity (`CharacterBody3D.velocity`, physics stays the truth, the clip's root motion is dropped) and from what the keys ask (`look_basis()` x `movement_input` x walk / sprint / crouch speed), lays it over the AnimationPlayer's pose through a weighted `SkeletonModifier3D` (`actors/player/player_mm_modifier.gd`, the skeleton's first child, `MotionMatcher.apply_pose(skeleton, weight)`; weight 0.18 s ramp to 1 on plain ground and back to 0 for armed, action, airborne, landing): the AnimationPlayer and the old locomotion logic keep running underneath (so hand-overs blend, the foot IK inputs are still set, jump / roll / climb / ledge / stagger stay the old systems). Unset, nothing changes. Checked with `PLAYER_MM_LOG=1 PLAYER_MOTION_MATCHING=1 godot --rendering-driver vulkan --windowed res://tests/manual/foot_ik_v2/foot_ik_v2_capture.tscn -- --out=X.png --hold=move_forward,sprint --act_at=22 --after=32`: log `PLAYER_MM clip ... (speed, wanted)` per switch; the sprint at 5.8 m/s picks `Sprint_A/B`, the start from standing walks through `Accel_*` / `Decel_*`. Not done: jump, roll, climb, ledge and stagger keep their own systems (now a blend at the hand-over), armed, only the hips and legs take the pose search (the weapon's arm pose stays the old system's), and walk 3.2 m/s of the player is a fast gait for this database (it reads as a jog). Needs a play test by the user before it is more than a switch.

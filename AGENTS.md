# AGENTS.md

Repository guidance for coding agents. Keep this file short and durable: no session history, live
coordinates, rejected experiments, or long feature specifications. Put active evidence in the relevant
`AGENT_TASKS/NNN_name.md` file and lasting lessons in the matching `docs/` file; Git preserves old revisions.

## Read before you work on...

The details behind the short rules below live in `docs/`. Read the matching file before touching that area.

| Area | Read |
|---|---|
| Building the C++ library, engine builds, native lessons | [docs/native_build.md](docs/native_build.md) |
| Running scenes, logs, traces, live debugging | [docs/running_and_debugging.md](docs/running_and_debugging.md) |
| Godot traps, retargeting, animation | [docs/godot_gotchas.md](docs/godot_gotchas.md) |
| Foot IK, stairs, movement | [docs/foot_ik_lessons.md](docs/foot_ik_lessons.md) |
| Climbing, vaulting, ropes, cover, run stop, inertia lean | [docs/climbing.md](docs/climbing.md) |
| Procedural walk and movement labs | [docs/procedural_walk_experiment.md](docs/procedural_walk_experiment.md), [docs/procedural_moves.md](docs/procedural_moves.md) |
| Hand grip, animation snap checks, playground performance | [docs/hand_grip_and_animation_checks.md](docs/hand_grip_and_animation_checks.md) |
| Kimodo locomotion set, pose search, motion matching | [docs/motion_matching.md](docs/motion_matching.md) |
| H3 / GVHMR / Kimodo video and clip generation, video reviewers | [docs/animation_generation.md](docs/animation_generation.md) |
| Character editor, retarget CLI, outfits | [docs/character_tools.md](docs/character_tools.md) |
| Parametric humans, clothes, hair, Blender | [docs/humans_and_clothes.md](docs/humans_and_clothes.md), [docs/blender_workflow.md](docs/blender_workflow.md) |
| Planet generation and rendering | [docs/planet_generation.md](docs/planet_generation.md), [docs/planet_lessons.md](docs/planet_lessons.md) |
| Measuring planet performance, lab switches | [docs/planet_measuring.md](docs/planet_measuring.md) |
| Plants and trees | [docs/tree_builder.md](docs/tree_builder.md) |
| Surface relief from photographs (SPOM), procedural surfaces fitted to photographs | [docs/photo_surfaces.md](docs/photo_surfaces.md) |

Older task files that cite an `AGENTS.md` section by name mean the text now in these files.

## Project and task workflow

This is a first-person experiment and learning sandbox (not a survival-horror game, despite the project
name) built with Godot 4.8 (Forward+, Jolt). Runtime code is C++ in `native/planet_crust`; GDScript is
left only in `addons/godot_ai`, a third-party editor plugin that updates itself (do not port or edit it).
Labs and checks are C++ too: `lab_*_native`, `check_*_native`, registered in `register_labs.cpp`. Explain Godot ideas briefly in plain language when building systems.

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

The stock engine is `E:\Godot\4.8\Godot_v4.8-stable_win64_console.exe`. `godot` below stands for it: it is
not always on PATH, and `scripts/check.sh` and `scripts/check_foot_ik_v2.sh` need it there.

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

The paths are for Git Bash; if a Windows Python made the venv, use `.venv/Scripts` instead of `.venv/bin`.

- `scripts/check.sh` is the project-wide lint, source size and GDScript parse check used by the pre-commit
  hook. The CI workflow is manual-trigger only. Keep the 1000-line ceiling per file (`.gdlintrc`, and
  the native sources) and the disabled `class-definitions-order`.
- There are no unit tests. Acceptance scenes live under `tests/manual/<domain>/`; temporary
  `tests/manual/_<name>_demo.tscn` scenes must be removed before commit.
- Area checks: `scripts/planet_check.sh`, `scripts/check_foot_ik_v2.sh`, `scripts/check_climb.sh`,
  `scripts/humans_check.sh`, `scripts/cloth_check.sh`, `scripts/visual_check.sh`.
- Use `godot --doctool` before web search for exact Godot APIs. Its XML has reliable class, method and
  property data but no prose; use primary web sources only for explanations.
- Use `rtk` for routine noisy Git/search output, but raw output for instruction files, exact numeric
  traces, failing checks and final pre-commit diffs. Rerun any filtered failure raw.

### Running scenes

- One game instance at a time: parallel runs share the GPU, `user://` and imports, and spoil each other.
- Run visible scenes windowed on the second monitor without focus: the non-console exe,
  `--windowed --position 2000,100`, and a temporary `override.cfg` with `window/size/no_focus=true`.
  Preserve an existing `override.cfg`, and delete yours after. Do not use `-WindowStyle Hidden`.
- Stop the game before handing control back to the user.
- A run that touches `GraphicsSettings` needs `PLANET_PRESET=...` set, or it overwrites the user's settings.

### Native C++

- First time on a machine or clone: `scripts/setup_native.sh`. Afterwards `scripts/build_native.sh`
  (`--double` for the double-precision engine). The library is required: the scripts it replaced are gone.
- After any C++ change rebuild **both** the single and the double library, then run the area's check
  (`planet_lab.tscn -- --native-check --earth` for the planet). A library of the wrong precision crashes the engine on load.
- Write new runtime computation in C++ from the start. Measure first, keep methods pure and callable from
  worker threads, return packed arrays, register the class in `register_types.cpp`, and extend a check.
- Never use `randf` / `randf_range` for anything that shapes a planet: the double build draws other
  numbers. Use `rng.randi()`.
- With the editor open the dll is locked: rename it before rebuilding, then restart the editor.
- Only voxel and Earth-size planet work needs the double engine (`E:\Godot\double48\bin`). It crashes
  with TressFX unless `addons/tressfx/tressfx.gdextension` is renamed to `.off`. **Do not commit** that
  rename or the `"Double Precision"` it adds to `project.godot`.

## Logs and live debugging

- Redirect large traces to files and summarize them; never print multi-megabyte JSONL or full regression
  output. Use `scripts/trace_v2.sh` (Foot IK v2), `scripts/trace_joints.sh`, `scripts/trace.sh` and
  `scripts/trace_query.py`. If a field is missing, add a flag there instead of a one-off analyzer.
- Copy the user's live trace out of `user://` before running any harness: harnesses overwrite it.
- A clean summary is not proof. Look at the values behind the visible symptom.
- Key debug prints on the skeleton instance id or actor path: test scenes hold several characters.
- Keep logging bounded and cheap; never rewrite a large file every frame.
- In `check_foot_ik*.sh`, a `godot ... >"$log_file" 2>&1` line must end with `|| true` before its
  diagnostic block, or `set -e` hides the failure.

## Repository conventions

- Use static typing, snake_case files/functions, PascalCase nodes/scenes, and `&"action"`
  `StringName`s for input actions. Never hardcode keys.
- Prefer composition: reusable behavior is a child node in `components/`; signals go up and calls
  go down.
- Keep test scenes beside their scripts. For hand-edited `.tscn`/`.tres`, `load_steps` equals all external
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

## Godot and animation rules

- Procedural bone corrections belong in a `SkeletonModifier3D`, not `_process()`. It can run more than once
  per tick, also with `delta == 0`: gate only time and history, and always reapply the cached output.
- Do not use `SkeletonIK3D` (it can silently do nothing); solve bones directly or reuse the project's solver.
- Stop an `AnimationPlayer` before changing a library attached to it.
- Actor forward is local `-Z`: yaw toward a direction is `atan2(-direction.x, -direction.z)`.
- Compare final bone quaternions, not Euler angles. Animation loop resets are real discontinuities: see
  `docs/known_issues/animation_loop_reset_seam.md`.
- When retargeting, check the bone names the map assumes, convert through both rest frames, then check a
  hand and the hips' travel axis.
- `CSGShape3D.use_collision` always makes a slow concave collider: use a `StaticBody3D` with a `BoxShape3D`
  for platforms. Collision is not ready on the first physics frame; settle about 30 frames before probing.
- A terrain mesh must split its cells along the same diagonal as `HeightMapShape3D`. If IK looks bad on
  terrain, compare the visible mesh with the collider first.
- An expensive search run every frame needs a cooldown on success as well as on failure.

## Foot IK and movement

- v2 is the only Foot IK. v1 was deleted: older notes that name its files are history. Do not port its behaviour.
- **A foot must never hover** (user rule): with no ground in reach, slide the body to a safe spot. Do not
  squat or leave the foot in the air.
- Keep authored poses on flat ground; IK engages only for real terrain differences.
- Do not cap joint speed: the foot lags its target and then clips or floats (what may be eased: `AGENT_TASKS/098`).
- Do not re-try stair fixes listed as failed in `AGENT_TASKS/028` and `030`.
- Every bug that escapes to live play needs a regression that replays the state that led to it. If a
  headless check and the user's live run disagree, the live run wins.
- Run `scripts/check_foot_ik_v2.sh` during work and before committing. On the planet use
  `planet_lab.tscn -- --ik-soak=SECONDS`.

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

## Animation, climbing and generated clips

- Run `scripts/check_climb.sh` after climb changes; if the climb looks wrong, check `clips_ok` first.
- Judge generated clips on the character (`tests/manual/animation/hy_clip_viewer.tscn`), not as stick figures.
- Keep a hand grab well under a physics tick (worst pass under about 8 ms).
- Video-reviewing models are unreliable: trust the lab's numbers and your own look at the frames.
- Generation tools share one 24 GB GPU: stop the other backends first, and start long batches only when
  the user says so.
- Epic's PoseSearch source may be read for ideas only, never copied.

## Humans, clothes and surfaces

- Fit clothes with general rules in `tools/blender/garments/fit.py`, not per garment; then rebuild every outfit
  and run `tools/blender/garments/test_build.sh`, `scripts/humans_check.sh` and `scripts/cloth_check.sh`.
- **No flat, painted surfaces on clothes and gear** (user rule): every material's detail has real depth,
  by parallax occlusion with its own shadows (SPOM) or real geometry.
- Check every garment and piece of gear from all round, above, below and into each opening: the inside
  must be drawn and nothing may show through.
- Do not evaluate an autogenerated rig from the mesh alone; compare it with its T/A pose and landmarks.
- Judge a procedural surface side by side with its photograph, as a lit view. Numbers alone have misled every
  time. Keep downloaded photographs out of the repo. The `procedural-texture` skill covers the workflow.
- Bake a procedural surface once and sample it; do not run the generator inside the parallax march.

## Procedural world, plants and planet

**Voxel ground (experiment, branch `voxel-spike`, 2026-11-09):** `planet_lab.tscn -- --voxel` swaps the planet's ground tiles for a voxel terrain (caves, digging), on a CUSTOM
engine only (`E:\Godot\double\src\bin`: Godot 4.8 double precision + godot_voxel v1.7 + `native/voxel_planet_module`, installed by `scripts/install_voxel_planet_module.sh`); the stock engine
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
approaches, and write new planet computation in native C++ (see "Native C++" above).
What we learned (how to measure frames and hitches, where the frame went, clouds, the air, saves,
engine traps): `docs/planet_lessons.md`; read it before changing planet rendering or streaming.

For performance: measure through `planet_lab.tscn`, compare numbers only within one run or between the middle
of three, and check that a forest walk really stands on land. Every shader loop needs a distance gate.

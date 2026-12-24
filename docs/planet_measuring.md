# Measuring planet performance

> Moved from `AGENTS.md` on 2026-12-24, word for word. All GDScript has since been ported to C++ (`native/planet_crust/src`): a `.gd` file named here is now a native class (one of `tests/` is run by the scene of the same name), and "script fallback" no longer exists.

### Measuring planet performance and looking at results

All of it runs through the lab, `godot --path . res://tests/manual/planet/planet_lab.tscn -- <args>`
(every argument is listed in the comment at the top of `native/planet_crust/src/planet_lab_native.h`; with no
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

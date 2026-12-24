# Native C++ library and engine builds

> Moved from `AGENTS.md` on 2026-12-24, word for word. All GDScript has since been ported to C++ (`native/planet_crust/src`): a `.gd` file named here is now a native class (one of `tests/` is run by the scene of the same name), and "script fallback" no longer exists. So the library is required, and the advice to keep a GDScript reference or not to port UI code is history. The 4.8 double engine is in `E:\Godot\double48`; `E:\Godot\double` is the older tree.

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
  (scons cannot start the compiler), run the venv's `scons.exe` from PowerShell with `C:\ProgramData\mingw64\mingw64\bin` first in `PATH` (`platform=windows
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
  check files under 1000 lines (move the overflow into a second file).

- **The double engine crashes on this project only because of tressfx** (single-precision DLL): rename `addons/tressfx/tressfx.gdextension` to `.off` while running it, restore after; start the exe with PowerShell `Start-Process`.
- **What needs the double engine, and what not to commit (2026-12-12):** only the voxel / Earth-size planet work (and planets above about 1,000 km) needs `E:\Godot\double`; the climb system, the playground and the labs run on the stock engine too. The double editor rewrites `project.godot` (adds `"Double Precision"` to `config/features`) and the workaround renames `tressfx.gdextension` to `.off`: **do not commit either** (`git checkout project.godot`, rename the extension back). `.gitignore` covers the `addons/tressfx/bin/~*` leftovers of a locked DLL and `override.cfg`. The proper fix is a double-precision TressFX build (or a double entry in the extension), not yet done.
- **Godot 4.8 (2026-12-14):** the stock engine is `E:\Godot\4.8` (the check scripts default to it; 4.7.2 stays in `E:\Godot\4.7.2`). The double engine was rebuilt from the 4.8-stable source in `E:\Godot\double48` (a git worktree of `E:\Godot\double\src`; the `voxel` and `voxel_planet` modules copied in, the rendering-server patch applied; `scons platform=windows target=editor precision=double accesskit=no angle=no`, needs `pip install zstandard` in the venv): `E:\Godot\double48\bin\godot.windows.editor.double.x86_64.console.exe`. The native library built against 4.7 loads on both. `project.godot` still says 4.7 until the 4.8 editor saves it (do not commit that line change with other work). `planet_check` on 4.8: all pass except `noise_golden_check` (it failed before the upgrade too).

# Running scenes, logs and live debugging

> Moved from `AGENTS.md` on 2026-12-24, word for word. All GDScript has since been ported to C++ (`native/planet_crust/src`): a `.gd` file named here is now a native class (one of `tests/` is run by the scene of the same name), and "script fallback" no longer exists. Notes on `foot_ik_preview.tscn`, `foot_ik_controlled.jsonl` and marker files are about the deleted Foot IK v1. The codegraph language caveat no longer matters for the C++ code.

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
checks - they never overwrite each other) are read with `scripts/trace_v2.sh` (native, no
Python): `--segments`, `--tips`, `--released`, `--body`, `--frame N`, `--check`, `--from/--to`.
Do not write inline Python to analyze traces or edit files; if a field is missing, add a flag
to `native/planet_crust/src/tool_trace_v2_native.cpp`. A v2 trace line carries its `run_id`, wall-clock `time` and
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

Logging must be bounded and cheap. `FootIKTraceWriter` (`foot_ik_trace_writer_native.cpp`) appends records and compacts
periodically; do not rewrite a multi-megabyte window every frame or emit unbounded editor output.
`foot_ik_controlled.jsonl.time` is animation time, while `render_fps` is the performance field.

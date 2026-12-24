# Foot IK lessons

> Moved from `AGENTS.md` on 2026-12-24, word for word. All GDScript has since been ported to C++ (`native/planet_crust/src`): a `.gd` file named here is now a native class (one of `tests/` is run by the scene of the same name), and "script fallback" no longer exists. **Foot IK v1 is deleted.** Paragraphs that name `player_foot_ik_modifier.gd`, the target coordinator, `foot_ik_preview.tscn`, `foot_ik_stair_lab.tscn` or any `check_foot_ik*.sh` other than `scripts/check_foot_ik_v2.sh` are history: keep the general lesson, do not run the commands.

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
floats (tried at 6 and 12 deg/frame). Debug tools: `LabJointFlash` (`lab_station_pad_flash.cpp`; red sphere on any
leg joint that turns more than the walk animation's own per-frame max x1.5, and on spine/shoulders/
arms over 6 deg; headless prints `[JointFlash]`), the trace has shoulders/arms and `camera_snap_y`.
The lab's `--foot-ik-v2-check` teleports the body: ignore turns across a > 0.5 m jump. macOS has no
`timeout`; `sed` cannot insert `\n`/`\t` in `c\`/`s` replacements - use the Edit tool.
v2 perf: measure with `--foot-ik-v2-perf` (per-part usec). The big costs were per-frame vertex work
and a fresh `PhysicsRayQueryParameters3D` per ray; the skinned sole lives in `foot_ik_v2_sole.gd`.

Foot IK tuning lab (the stairs walk up, changing IK values live): `godot --path . res://tests/manual/foot_ik_v2/foot_ik_v2_session.tscn -- --from=4 --to=4 --cam-feet-flip --ik-tune --walk-frames=420`
(`LabIkTunePanel`, `lab_ik_tune_panel_native.cpp` and `lab_ik_tune_replay.cpp`). Sliders set the native knobs through `FootIKV2CoreNative.set_tunable(name, value)` (the `tenv()` lookup in `foot_ik_core_native.cpp` reads a set value before the
environment variable; every experiment knob is listed in the panel's `KNOBS`). Pause / Play / Tick -1 / Tick +1 / scrub bar: going back restarts the scene and replays to that tick with the knobs as they are (the walk is
scripted and repeatable). Slow motion (default 1/24, like the videos) steps ONE game tick every slow/60 s of real time with the tree paused in between; never use `Engine.time_scale` for it (the engine keeps stepping
physics and each tick shrinks, so tick counts, the walk length and the cloth step all stop matching the recordings), and `Engine.time_scale = 0` does not pause physics either. Pausing also freezes the nodes that are
`PROCESS_MODE_ALWAYS` (the player's AnimationPlayer is, for the debug menu preview), or the character keeps moving while the cloth stops. The first 60 ticks run before the first pause: the character is still dropping
and the cloth settling until about tick 42, and a pause earlier than that shows the clothes off the body. Camera: drag to orbit the feet, wheel to zoom. The climb is ticks ~42-270, the run ends at the top edge (~302).
Every tick played one per frame (Play, Tick +1, the last 30 ticks of a seek, the "Record to end" button) is RECORDED in `LabIkTunePanel` (`rec`: skeleton pose, body, debug markers, heel-to-tip lines, overlay text; `_snapshot` / `_apply`):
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
[012](../AGENT_TASKS/012_foot_ik_ramp_cross_slope_penetration.md)'s "Wired into a runnable
script" section and [015](../AGENT_TASKS/015_foot_ik_architecture_direction.md), point 6): it runs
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

A box-vs-points geometry test (no physics query) is cheap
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
[archived task 008](../AGENT_TASKS/archive/008_foot_ik_platform_edge_safety.md))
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

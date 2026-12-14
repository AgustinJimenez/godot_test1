# 110 — Native procedural walk from Masculine V2

**Status — Built, reel-only, awaiting your live review.** `ProceduralWalkNative` (`native/planet_crust/src/procedural_walk_native.cpp`)
fits a gait profile to the retargeted `HY_Walk_Masculine_v2` and generates a looping walk from that profile alone. It is in
[HY Clip Reel](../tests/manual/animation/hy_clip_viewer.tscn) as the reel-only entry `Procedural_Walk_Masculine_v2` (Walk, V2) and as a
panel next to `HY_Walk_Masculine_v2`. Source JSON, catalog, default selection and gameplay locomotion are unchanged. Nothing is committed.

## What exists

- **Native:** `ProceduralWalkNative.extract(reference, rig, map, options) -> profile` and `generate(profile, rig, map, params) -> Animation`
  (params: `cadence` steps/min, `step_width` metres between the ankles, `fps`, `skeleton_path`). Both precisions are built; the check passes on both.
- **Profile:** a plain Dictionary. Period and cadence, heel-strike and toe-off phases of both feet (phase 0 = left heel strike), the ankle
  separation, the leg length, and 73 periodic channels of 8 Fourier harmonics: pelvis position, both ankles' paths, global turn of the pelvis,
  spine chain, head, shoulders, arms, hands, feet and toes (relative to the rest pose), the knee's bend direction and the thigh and shin twist.
  Positions are in leg lengths, measured in the rig's own left/up/forward frame. No source frames, residuals or clip are kept.
- **Generate:** the pelvis and ankles come from the curves, each leg is solved from the target rig's own segment lengths (two-bone solve, bend
  plane from the knee direction curve, twist from the curves), the rest of the body is posed from the rest pose plus the curves. Cadence only
  rescales time; step width moves each ankle sideways by half the change, and the legs adapt.
- **Reel:** panel with a compare mode (walk variation off on both sides), a source/procedural switch that keeps the stride phase, pause, speed and camera, cadence and
  step width sliders, reset, and a readout (source, cadence, width, contact phases, current phase, planted/swing). A missing native class is shown on screen.
- **Check:** `godot --headless --path . res://tests/manual/animation/hy_procedural_walk_check.tscn` (`HY_PROCEDURAL_WALK PASS|FAIL`), run on
  both engines. `hy_procedural_walk_capture.tscn -- dir=OUT` writes front/back/side contact sheets (source, procedural, wider and faster).

## Results (2026-12-13)

- Contacts of the Masculine V2 stride (one stride, 1.30 s, 92.3 steps/min): left strike 0.00, left toe-off 0.58, right strike 0.50, right toe-off 0.09;
  one strike and one lift per foot, nothing ambiguous.
- Fit against every reference frame: worst 2.5 mm in a foot path, 0.7 deg in a rotation (8 harmonics; 6 give 4.1 mm / 1.4 deg, 4 give 12.8 mm / 4.6 deg); the clip loops, so the seam is 0.
- Generated from the profile only, against the aligned reference over 40 phases: worst bone turn 1.1 deg (toe), worst bone place 6.3 mm (shin); knee
  outward bow 10.7 mm both (the reference's own, after the 0.85 alignment); knee flexion 10.5-71.7 deg (reference 10.3-71.9), never bending backward.
- Skinned sole vertices: lowest point 1.2 mm under the reference's floor, mid-stance hover 2.1 mm (reference 1.7), stance drift 8.9 mm (reference 8.2).
- Parameters: +100 mm step width gives exactly +100 mm and the same period; cadence 110 gives period 1.091 s and the same width; heel and toe timing matches
  the profile within 0.001 of a stride. Legs 15 % longer: the curves (in leg lengths) differ by 0.0004, nothing is fixed to one rig.
- Loop: the wrap step is 1.75 deg against a 7 deg biggest ordinary step.
- Contact sheets (front, back, side, two cycles): the procedural row is indistinguishable from the source row; the wide, faster row has visibly more
  separated feet with natural knees.
- `hy_walk_knee_check` and `gvhmr_library_check` still pass.

## Review (2026-12-13, three read-only agents) and what changed

Fixed: stride/phase mapping in the panel for a source clip longer than one stride, library mutation before the player stopped, cadence edits shifting the
phase, sliders acting on the source clip, raw view of the procedural entry, extraction guards (zero key spacing, empty or duplicate tracks, no toe-off,
two strikes, thigh as root, zero-length segments, loop detection in single precision, only `LOOP_LINEAR` wraps), the fit report adding the seam trend back,
harmonics default 12 -> 8, and the check (a missing shoe mesh or channel now fails, the stride seam is asserted).
Left as they are: contacts come from ankle/toe heights, not shoe soles; no pivot or stance lock is solved (the profile's curves carry them); the check
runs one second leg length (+15 %); the capture sheets show the same stride twice for `cycles=2`.
`scripts/planet_check.sh` fails only `noise_golden_check` (hash mismatch, a planet noise golden that this change does not touch; not investigated);
`humans_check.sh`, `hy_walk_knee_check` and `gvhmr_library_check` pass.

## Not done / next

- Only this one stride (fitted to a single Masculine V2 stride); other gait profiles, terrain, stairs and steering are deferred as planned.
- Stance foot slide (about 8 mm off a straight line) is inherited from the reference; a stance lock from the contact intervals would remove it.
- Your live review of the reel entry (`hy_clip_viewer.tscn`, Walk > V2 > Procedural_Walk_Masculine_v2).

## Design

The [old lab](../docs/procedural_walk_experiment.md) sampled all 73 MotusMan
bones for its reference walks. Reuse its contact and comparison lessons. This
time the generator takes only an editable gait profile, target rig measurements
and a single neutral pose. It must still work after releasing the reference clip.
No per-frame source skeleton, pose residuals or hidden animation blending.

Keep extraction, curve fitting, pose generation and leg solving in native C++
under `native/planet_crust/src`. Use GDScript for reel controls, scene setup and
test orchestration. Build a temporary Godot Animation from the generated cycle
when the profile changes so the existing player can play, pause and seek it.

## Stages and checks

1. **Measure the reference.** Use `GvhmrPack.retarget` on a private rig with the
   current catalog settings, including 0.85 knee alignment. Disable random walk
   variation on both sides during comparison. Find consecutive same-foot heel
   strikes and toe-offs from shoe height and motion, accounting for backward
   foot travel in an in-place clip. Inspect the timing and choose a complete
   representative stride. Report missing or ambiguous contacts before fitting.
2. **Extract a compact profile.** Set phase zero at left heel strike. Record
   cadence, per-foot contact intervals and separate left/right curves for foot
   paths, roll, heading and knee direction. Include pelvis bounce, sway and
   rotation, torso counter-turn, head stabilization, shoulder swing and elbow
   flexion. Measure in a consistent body-facing frame, scale distances by leg
   length and retain natural asymmetry. Fit periodic curves with a small fixed
   knot budget and check errors against every reference frame in the stride.
3. **Reconstruct in C++.** Evaluate pelvis and foot targets from phase, preserve
   heel/toe pivots and solve each leg from its measured segment lengths. Use
   knee direction to choose the bend plane and measure resulting knee flexion.
   Check reach and continuity near extension. Build the upper body from the
   neutral pose and profile curves. Avoid applying knee correction twice.
   Generate a second cycle with wider steps using the same profile and no
   source clip. Verify the feet separate without changing cadence.
4. **Compare in the reel.** Keep Walk → V2 → Masculine as the reference and
   add a reel-only Walk → Procedural → Masculine entry. Provide a toggle that
   preserves stride phase, camera, zoom, speed and pause state, including when
   the reference contains several strides. Show source, cadence, step width
   and contact phase. Start with step width and cadence controls plus reset.
   Keep raw playback available for the source only. Restore normal variation
   settings when leaving comparison. Report native build failures visibly.
5. **Verify before review.** Add a headless check for independent generation,
   valid poses, contact timing, parameter response and loop continuity. Compare
   every bone over the aligned cycle and inspect final skinned shoe soles for
   floor penetration, hovering and stance drift after accounting for travel.
   Report worst frames, knee alignment and seam rotation changes against the
   reference. Check a second leg length to catch fixed rig assumptions.
   Rebuild single and double precision, run the new check on both, then run
   the existing knee, animation library, human and planet checks.

## Visual acceptance

Capture synchronized front, back and side comparisons for at least two cycles
on the second monitor in the background. Review weight transfer, knee bow,
foot crossover, toe roll, arm timing and loop smoothness. Stop the test scene
after capture. Keep this experiment reel-only until the user reviews it live.
Defer terrain, stairs, steering and additional gait profiles.

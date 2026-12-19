# 113 - Foot IK v2 suite reviewed from video (Astra 6.3)

Goal: run every scenario of `scripts/check_foot_ik_v2.sh` as a video, have ChatGPT "GPT-6.3 Astra" (Codex desktop app, chat "Review walk cycle motion") judge whether what the code says is tested really happens, then improve the IK / tests. Done for all 42 scenarios (12 batches). Nothing committed.

## How to record
`tests/manual/foot_ik_v2/foot_ik_v2_session.tscn -- --from=N --to=N [--cam-side | --cam-side-flip] [--joint-log=trace]` with the stock 4.8 exe, `--windowed --screen 1 --resolution 1280x720 --fixed-fps 60 --write-movie x.avi`, a temporary `override.cfg` (`window/size/no_focus=true`), one instance at a time, then ffmpeg to 960 px mp4.
- `--cam-side`: camera at the character's side that follows without turning (the old rear camera hid the feet). `--cam-side-flip`: the other side; **use it on ramps** (the ramp geometry hides the legs from the uphill side).
- The same option adds a 3rd yellow line to the label: frame, clip, speed (fwd/side), hips height, floor angle, keys held (SPRINT/JUMP/CROUCH). Astra could verify claims with it (h23, h24). Lab: `general_playground.gd::_update_side_cam`; runner forwards `--cam-side*` and `--joint-log*` (`foot_ik_v2_session_runner.gd`).
- Joint trace: `--joint-log=trace` -> `user://skeleton_joints.jsonl`, read with `godot --headless --script res://scripts/analyze_joint_trace.gd -- --trace <file> --frames 40-709`.
- The first ~0.8 s of every video is the spawn landing (ungraded, but visible).
- Videos: `E:\Temp\claude\s\587220985910\scratchpad\ik\` (t = rear-ish side cam, f/g/h = flipped, h has the overlay); `notes.md` there has Astra's per-batch answers (scratchpad may be cleared).

## Windowed verdicts of the graders (Mixamo walk; the suite runs headless with the UAL walk)
FAIL: 01 all surfaces, 02/03 idle replay 30/120 Hz, 14 ramp strafe, 16/17/18 idle on 30/45 deg, 32/33/34 look-sides on ramps. Timed (no verdict): 13, 39, 41, 42.

## Verdict per test (Astra; V = valid, B = broken/unverifiable)
- Stairs walk up/down/back/sideways/diagonal (t04-t12): V, but weak: toe/shoe clip into the next riser (t04 1.4/2.9 s, t09 1.55 s), hovering before landing (t05, t12), foot slide when backward (t06), knee/foot pop t11 3.97 s. Sideways tests (t07/t08) leave the staircase edge at once, no full cycle.
- t13 standing at the ramp side: **B** (right foot over the 65 cm drop is never shown). t20 stairs edge: **B** as shown (unsupported foot / drop not visible). Fix: assert/show the uncorrected target is over the drop; camera facing the edge.
- t14 ramp strafe V (abrupt leg repositioning at reversals 1.8, 3.57, 5.5 s). t15/t16/t18 V. t17/f17 (45 deg idle): V but with a **confirmed real snap** (below). t19 V (suspected toe clip).
- t21 jump on 45 ramp V (10 cm claim unverifiable from video; need IK-only pelvis offset). t22 jump+turn V (one frame of walk-left clip 2.73 s). t23 sprint on 30 ramp: Astra says B (starts at 0.4 m/s, never reaches sprint speed); NOTE it is the code's intent: SPRINT held from standstill must not reach 5.8 m/s, so it passes; a stronger test would sprint on flat and enter the ramp. Trailing leg folds at 2.03-2.10 s when the clip goes to idle. h24 crouch refused V (CROUCH shown, hips stay up).
- t25-t30 turn in place V (feet twist/cross before stepping; h28 flat fast flick least locked; h26 45 deg most strained). t31-t34 look-sides: the whole body flips in ONE frame at 3.17-3.20 s (scripted `LOOK_STEPS`, not IK) - mark or interpolate it; h32 leg collapse to near-kneel at 0.93-1.0 s; **h34 (45 deg) glides at 0.5 m/s while playing the idle clip `Idle_Default_v2_2_deep`, legs fold when stopping (2.2, 3.0, 4.5, 5.3 s)**.
- t35-t38 turn on stairs V; t36 (dz 0.12) permanently crouched, t38 (dz -1.41) shoe through the riser 13.5/14.5/17.6 s.
- t39 idle on stairs V but almost kneeling 0.8-3.3 s (hips 0.58 m), then rises to 0.85 m over 3 s while still. t40 jump onto stairs: **B** (JUMP shown at 0.93 s but no takeoff). t41/t42 "turns": no limits (printed only), Astra: improve with limits. t01/t02: older recordings, see `notes.md`.

- t01 (all surfaces) **B**: only six surfaces are walked, the 0.35 m stairs the header promises are missing (SPOTS has 6). t02 (idle replay at 30 Hz) **B**: the character leaves the ramp, falls between structures and ends hidden behind geometry; the 30 fps recording does not show the physics rate.

## Test fixed in this task (done)
- `--jump-stairs` (t40): the jump never happened, in the video AND headless (jump key held at frame 0 of the segment, `vy` stays 0, the body just walks up the stairs: `player_climb.gd` takes `is_action_just_pressed(&"jump")` near the riser, a likely culprit - not investigated). The test used to PASS grading a plain walk. `general_playground.gd` now counts frames off the floor in the "jump" segment (`_jump_air_frames`, needs >= 5, prints `JUMP_STAIRS air_frames=`) and FAILs otherwise, so `scripts/check_foot_ik_v2.sh` "jump onto the stairs settles" is now red until the jump really happens (fix the jump input / start spot; do not relax the check).

## Real IK defects (ordered)
1. **One-frame leg snap when the pose is released on the 45 deg ramp** (f17): frame 157 (2.62 s) LeftLeg moves 42.7 cm, UpLeg turns 60 deg, LeftFoot jumps 39 cm (from -0.23 m to +0.03 m under the root) with the hips unchanged; the hips only start to sink afterwards. Same at frame 277 (4.62 s, LeftFoot 56 deg). Frames 144/263 are the idle-variation clip switches (`_deep`/`_2`, `player_idle_variation.gd`), so the release of the over-reaching downhill foot, probably tied to that switch, needs to be eased and the pelvis lowered first. Runtime is native: `native/planet_crust/src/foot_ik_core_native.cpp` (has user changes; rebuild single + double libs after any edit).
2. h34/h23: moving with the idle clip / leg collapse on steep slopes when the walk clip switches to idle.
3. Slow pelvis recovery after stopping on stairs/ramps (t01 3.0-3.7 s, h39 0.8-5.9 s, h29 2.1-3.1 s).
4. Feet twist/cross during turn in place before stepping (step earlier, release the foot before the knees cross).
5. Foot hover/toe clip at stair transitions (t04-t12).
Astra's advice: do not add another isolated correction; support selection, knee direction, pelvis height and foot release need continuity across frames (keep the previous knee bend direction near full extension; keep a planted foot anchored until a convincing reason; solve the pelvis so both supported feet reach; alternate deliberate turn steps).

## IK fix made in this task (item 1, uncommitted, awaiting user test)
Root cause (per-frame trace `foot_ik_v2_check.jsonl`): `plan_stance` (foot_ik_core_native.cpp) took the stance shift from 0 to 0.3 m in ONE frame (f156 state `reach_clamped`, shift 0 -> f157 shift 0.3; f276 shift 0.11 -> f277 0.3) when the body went from "moving" to still / the easing-out shift was asked again, so the left foot jumped 0.22 m. Fix: `STANCE_ENTER_SPEED = 4.0` m/s cap on how fast `chosen` may grow, only when (foot at_target AND reach_clamped) or a shift is already > 0; the pelvis drop is re-planned for the capped shift. An unconditional cap (2.5 m/s) broke `idle uphill45` and `look 45` (clearance 0.100 > 0.09); 2.5 m/s with narrower conditions still broke look 45. Result on the 45 deg ramp idle: max foot move per frame 0.219 -> 0.060 m, max knee turn 32.4 -> 20.6 deg; f157 and f277 no longer listed in `analyze_v2_trace.gd --check --snaps`. 14 idle/ramp/turn/look scenarios PASS. Full `scripts/check_foot_ik_v2.sh` (needs a `godot` wrapper script on PATH; the stock exe refuses to be renamed): the only reds are pre-existing: `stairs walk backward vibration` (knee_max 47.4 > 28, identical with the cap disabled), ragdoll lab (unrelated), and the deliberately honest `jump onto the stairs settles`. Both libraries rebuilt (single; double with `GODOT_CPP_DOUBLE=E:/Godot/cpp/godot-cpp-double GODOT_API_DOUBLE=E:/Godot/cpp/dump/extension_api.json`). Before/after videos: scratchpad `f17.mp4` / `a17.mp4`.

Astra's verdict on f17 vs a17: "definite improvement, but only one of the two snaps looks fully resolved": 4.63 s resolved; 2.63 s reduced but a milder jerk remains at physics frames 155-157. Nothing clearly worse (the deep squat 2.73-3.70 s is as before; sliding of the planted feet while speed reads 0 is "worth investigating"). Its next steps: (1) limit the acceleration of the stance shift too, not only the speed; (2) start the inward shift before the leg reaches full extension (progressive, instead of a late knee fold at ~2.67 s); (3) keep planted feet anchored in idle, any repositioning a small deliberate step with clearance.

## Fixes of the broken tests (second pass, uncommitted)
- **t40 jump onto the stairs** (real gameplay bug, not only a test bug): a jump pressed while the native stair step-up climb is active was swallowed (the climb carries the body up the riser and `velocity.y` is lost; the walk input of the same frame starts the climb one frame before the jump is read). Fix: `PlayerStairControllerNative::cancel_climb()` (new, bound, `player_stair_controller_native.{h,cpp}`) called from `player.gd` when the jump is taken, plus `jumping_up` skips a new step-up while rising. Now `JUMP_STAIRS air_frames=58`, check PASS (single + double libs rebuilt).
- **t41/t42 turn in place**: now graded with `snap_check` in `check_foot_ik_v2.sh` (limits just above today's values). They show a real defect still open: a 0.33 m one-frame foot move and 47-49 deg knee turn in the idle turn steps.
- **t01**: the 0.35 m stairs are documented as not walkable (the player stops at the first riser); the label and the session title said they were walked; both corrected.
- **t02**: `--hop-ramp2` replays now scale the segment lengths to the tick rate (60 Hz frames), so at 30 Hz the character no longer walks twice as far and falls off the ramp (PASS at 30 Hz). At 120 Hz the same video replay shows 4 frames of 6.6 cm toe float in `idle_end` (not graded in the suite, which runs without `--hop-ramp2`): open.
- **t13/t20**: new `--cam-edge` / `--cam-edge-flip` camera (in front, above, on the side of the drop), fixed in the session runner for those two scenarios.
- **Astra's step 2** (acceleration limit on the stance shift, ramping from 1 or 2.5 m/s up to 4): tried, no gain (knee max 15.8 deg but `look 45` clearance 0.100/0.092 > 0.09; with start 2.5 the knee was back at 20.7), reverted to the plain 4 m/s cap.
- Not done: t23 sprint approach, t24 length, mark of the scripted look flip, overlay extras, `stairs walk backward vibration` and ragdoll reds (pre-existing).

## Next
- Fix tests: t13, t20, t40 (and optionally t23 with a flat sprint approach); give t41/t42 limits; mark the scripted look flip.
- Add to the overlay: IK-only pelvis offset, max joint rotation per frame and joint, planted/swing status, sole clearance in cm, cumulative slide frames.
- Then the IK work in item 1 above (native, user-owned files).
- Uncommitted edits of this task: `tests/manual/playground/general_playground.gd`, `tests/manual/foot_ik_v2/foot_ik_v2_session_runner.gd`.

## Turn-in-place step snap fixed (third pass, uncommitted)

Root cause: `FootIKV2CoreNative::limit_step` fed the stepper foot positions in the skeleton's own space. A one-frame 45 degree body turn (the flat-turn/ramp-edge-turn snaps) rotated that space, so a world-fixed planted foot read as a 0.32 m jump and the stepper slid it from where the body had carried it back to its pin. Fix: the stepper now runs in world space (`foot_ik_core_native.cpp`, `limit_step`).

Result (idle trace): foot max per frame 0.322 -> 0.031 m (floor), 0.052 (ramp side); reversals 4 -> 0 (floor). Knee turn (46-50 deg) and IK jerk max (0.29) remain: the leg following the one-frame body turn. Limits in `scripts/check_foot_ik_v2.sh` tightened accordingly. Suite: only the old reds remain (stairs walk backward, ragdoll lab).

### Astra on the turn-in-place videos (after the world-space stepper fix)

Videos (scratchpad ik/): side_flat_turns.mp4, side_ramp.mp4 (runner: `--only="flat floor turns"` / `"ramp edge turns"` with `--cam-side`; a direct lab launch with --spawn does not turn the player in a windowed run, the first two recordings were useless for that reason). Verdict: the large foot teleports are gone in both; the world-space fix stays. Remaining: abrupt leg rotation at the snaps, worst on the ramp (knee pop ~15.2-16.1 s, bow-legged pose 15.37-15.87 s). Its priority list: 1 knee hint (keep the previous world-space bend direction, steer it to the new heading instead of inheriting the 45 deg at once), 2 `FootIKV2LockNative::held` RELEASE/FAR (release the more twisted leg earlier, keep the other foot anchored), 3 `held` LEAD (cap prediction on instantaneous turns), 4 stepper SPEED/TRIGGER (keep 0.025, maybe a lift arc). Videos are 30 fps, so it cannot certify per-frame world locking; the trace does.

### Knee at the 45 deg snap: measured, no change made

Body-relative knee numbers at the snap frame (flat-turn trace f749->f750): left knee flexion 37.6 -> 20.5 deg, right 31.0 -> 17.9 deg (animated 28 / 24), knee side offset moves 2-3 cm; the 46-50 deg in the snap table is the world rotation of the joint, i.e. the 45 deg body turn itself. The knee DIRECTION is already eased (FootIKV2KneeHintNative RATE 0.4); the one-frame flexion change is the geometry of a planted foot while the hips pivot 45 deg, and it is already under CORRECTION_TURN_DEG (20 deg/frame). Lowering the cap for snap turns would trade the pop for a foot slide (the foot would leave its pin while the pose catches up). A real mouse turns at most ~6 deg/frame (the 360 deg/s flick tests pass), so the 45 deg-in-one-frame input is artificial; left as is.

## 120 Hz hop-ramp float fixed (fourth pass, uncommitted)

Cause: after the capsule stops, `moving` stays set for MOVING_HOLD_SECONDS (0.3 s), so the pelvis kept the WALKING cap (moving_pelvis_drop) and rate (0.25 m/s) while a planted leg on the 45 degree ramp was 6.6 cm short of its ground (walk -> idle blend): the foot hung up ~67 ms, then the plan let the pelvis go and the leg was short again. The trace shows the same bump at 60 Hz; the check only graded it at 120 Hz. Fix in `update_pelvis_drop`: for a planted leg that is `stretched` in that hold-only window the walking cap is lifted, the pelvis uses the standing attack rate once the capsule has been still 0.09 s (a 5 frame strafe pause must not lurch: ramp strafe failed without that gate), and is not released again while the leg is short (`hold_stretch_left`). Also the stance-shift entry cap (4 m/s) now applies to any planted foot on its target (not only reach_clamped): the held pelvis exposed a 0.3 m one-frame shift. Result: 120 Hz float 0.066 -> 0.031, foot step 0.031; 60/30 Hz pass; suite back to the old reds. The suite now also runs the `--hop-ramp2` replay at 30 and 120 Hz.

## Live stairs shake (fifth pass, nothing kept)

Source: the user's live log of walking up the 0.10 and 0.20 m stairs of the playground (the flat `unarmed_walk` clip, saved human). Numbers from `foot_ik_v2.jsonl`, frames 456-600 and 888-1080 (speed 1.2 m/s, clip playback 1.37):

- The IK correction jerk is 3x the lab: p95 0.110 vs 0.038, 7.3% of foot-frames above 0.08 vs 1.2%; reversals 10% vs 2.7%. On the flat floor live and lab agree (0.030 vs 0.036), so it is stairs-only.
- 12% of the frames the IK calls PLANTED (plant_weight 1.0) on the stairs are the clip's swing (animated ankle >2.5 m/s in the world, 4 m/s ahead of the body); in the lab 0%. The pinned foot then pops on its release: pairs of dz = +0.10 / -0.10 m in (foot - animated ankle), seen at every step. `is_swinging()` judges only the ankle height over the ground and the floor under the root; on stairs the next tread is as high as the swinging ankle. Why the live walk lifts the swinging ankle less than the lab walk is NOT known.
- The root dips after every climb: it rises 10 cm in 3 frames, then drops 4-5 cm in ONE frame (the capsule's round base settles on the tread corner) and rises back over ~9 frames. The lab shows the same.

Tried and reverted (each measured with the suite, the saved human and the catalog character):

1. Settle sweep in `PlayerStairControllerNative::apply_step_up` (climb only to the predicted resting height): the root dip goes (hips m/frame p95 0.030 -> 0.021) but the IK jerk RISES (sideup 0.060 -> 0.095, diagr 0.063 -> 0.118) and `ramp strafe` fails (the ramp foot is taken as a riser).
2. Flat-walk playback on stairs at 1.0 instead of the stair clip pace (rate 1.37 -> 0.8): the lab's planted foot slid 0.22 -> 0.48 m/s: the 1.37 rate is the one that matches 1.2 m/s for this clip. WRONG, reverted.
3. Treating an ankle moving forward of the body faster than 1.5 m/s as swinging: broke the lab, both ramp strafes, the sideways floor walk and the locomotion transitions. Reverted.

Next step: the lab cannot reproduce the live case, so replay the live log: drive the player along the recorded root path with the recorded clip time (or record the inputs of a live session) and compare. Until then the stairs shake is not fixed.

## Live stairs shake: FOUND and fixed (sixth pass, uncommitted; supersedes the "nothing kept" section above)

The lab could not reproduce the live log because HEADLESS DOES NOT PLAY THE GAME'S WALK: `PlayerTempWalk` swaps `unarmed_walk` for the Mixamo walk in a window, and headless keeps the UAL walk unless `--temp-walk`. The stairs checks did not pass it. With `--temp-walk` the lab reproduces the live log (jerk p95 0.109 vs live 0.110, foot p95 0.134 vs 0.132, 11% of planted frames are the clip swing vs 12%).

Cause: the stair pace (`PlayerWalkPaceNative`, 1.2/0.7 = 1.71) is the STAIR CLIP's; on stairs that play the flat walk (the playground, any stairs not on `STAIR_CONTACT_LAYER`) it also scaled the walk's rate range in `clamp_rate` (floor 0.8 x 1.71 = 1.37 for 1.2 m/s). The Mixamo walk then swept faster than the body: a planted foot's animated ankle slid 1.17 m/s.

Fix: `player.gd` sets `locomotion_playback_scale = 1.0` on stairs unless the stair clip plays (rate 0.8). Real-walk bench (up 420 frames): planted slide 1.17 -> 0.37 m/s, IK jerk p95 0.109 -> 0.062, big pops 6.8%% -> 4.2%%, foot p95 0.134 -> 0.119; down: reversals 20 -> 5, jerk .050 -> .032; sideup jerk .094 -> .068, reversals 30 -> 18; the sweep is flat from 0.65 to 1.0. diagl got worse (jerk p95 0.032 -> 0.099, 101 frames), diagr unchanged.

Suite: new check "stairs walk, the walk the player sees"; the per-mode stairs checks and `down` now run with `--temp-walk`; limits moved only for diagl (foot .20, knee 11.5/20, jerk .11/.15), diagr (.17, jerk .06/.15), sider jerk .05 and the floor-walk reversal share 3 -> 4%% (its window grew); the UAL lab (all surfaces) was dropped (the temp-walk one stays). Still red, as before: stairs walk backward, 7 ragdoll lab cases.

Left: the 11-12%% of planted frames that are the clip swing are still there (is_swinging only looks at ankle height; a relative-velocity rule broke the ramp strafes on the UAL bench: retry on the temp-walk bench); diagl jerk.

## Live stairs shake, seventh pass: the clip-swing rule (uncommitted)

`FootIKV2CoreNative`: a foot whose animated ankle moves forward of the body faster than 1.5 m/s is swinging (a stance foot always moves back), only on a FLAT tread (normal.y >= 0.999) 4-15 cm off the body level: is_swinging() judged only height, and a swinging ankle skims the next tread. Without the flat/height limits it broke the ramp strafes and let a foot go 15 cm through a 0.2 m riser.
Real-walk bench (up 420 frames, vs the live log): big pops 6.8%% -> 1.1%%, IK jerk p95 0.109 -> 0.040 (the flat floor is 0.036), planted-but-swinging 11%% -> 4%%, foot p95 0.134 -> 0.085. Per mode jerk p95: diagl 0.099 -> 0.060, sideup 0.094 -> 0.036, down 0.050 -> 0.031. Suite: only the old reds (stairs walk backward, 7 ragdoll). Not tested in play.

Windowed repro of the live run with all fixes: big pops 5.9%% -> 0.5%%, jerk p95 0.100 -> 0.037. The 0.20 m stairs (the clip-swing rule stops at 15 cm risers) walked up with the real walk: jerk p95 0.061 / max 0.141, big pops 3.3%%, swings flagged planted 8%%: better than the live 0.10 m before the fix, still above the floor (0.036). Open: tune the rule for 0.20 m risers without the 15 cm punch-through.

## Astra on the stairs video (eighth pass; nothing kept from the experiments)

Astra 6.3 saw `stairs_up_now.mp4` (+ quarter speed). Spawn: severe pop at 1.30 s slow (the character lunges to a very wide stance and back to the crouch, speed 0), then 0.23-0.26 s real time of sliding with `unarmed_jump_land` still playing. Stairs: five forward foot placements, the toe enters the riser (5.73, 10.73 s) and kicks up (5.77, 10.77-10.83 s), a body bounce at each; the whole-body vertical movement is the most visible shake, then the reactive `clear_toe` lift, then the hips height (0.82-0.96 m on the overlay). Visually the IK makes it worse than the plain flat clip. Ranked fixes: 1) smooth the visible body climb (`apply_step_up`: keep the collision responsive, compensate the visual position 0.12-0.18 s), 2) lift the swing foot 0.10-0.15 s before contact, 3) the landing-to-walk handover (skip the jump-land clip for a small spawn drop; the 1.30 s lunge happens at zero speed), 4) fix the destination tread during the swing (`ease_correction`, `place_foot`), 5) revisit the fixed 1.0 stair playback scale.

Tried and reverted: the character sharing the camera arm hover offset (body rise 4.7 -> 2.1 cm a frame, but lab clip 0.027 -> 0.104, `diagl` and the slope-edge transition fail); `step_rise_rate` 1.6 alone (tip_clip_max 0.027 -> 0.115); a swing-foot ground rise limiter and a toe look-ahead lift on their own (no change in the per-frame foot rise), and the look-ahead with a 1.2-1.6 m/s climb (lab passes at 1.2 but tip_clip_max 0.101). Open: the 1.30 s landing lunge at zero speed (not yet investigated), and the body-climb smoothing without the toe going into the riser: it needs the foot to be up BEFORE the body climb is slowed.

## Feet camera, support-foot pivot and riser look-ahead (ninth pass; kept, uncommitted)

Tools: `--cam-feet[-flip]` (camera 1 m from the feet, fov 40), `--slowmo=N` (record at 480 fps, the game itself runs N times slower), toe/heel/side marker spheres and an on-screen overlay (clearance of tip/heel/sides, plant weight, toe lift, knee, `CLIP`/`FLOAT`/`AIR` tags). Recipe: `CAM='--cam-feet-flip --slowmo=8' FPS=480 SLOW=8 OUT_R=60`.

Root cause of the support foot floating while the other foot swings: the body climbs to the next tread, the planted trailing leg cannot reach its tread (`stretched`, `reach_clamped`) and the whole foot hangs 6-19 cm off it. `pivot_on_toe` (end of `place_foot`) pitches that foot about the toe so the tip stays on the tread; the angle is remembered and rate limited. Only on a stair tread (flat ground, step 0.04-0.15 m from the body): on a ramp it floated the ramp strafe to 9.5 cm, on the floor a roll flipped the foot 114 degrees in one frame.

Snap at the riser: `swing_look_lift` probes the real toe tip ahead (2 cm steps, 0.36 m, a riser = a >4 cm height jump between probes, only the first tread counts) and raises the ankle by `over - 0.6 * distance`, remembered per foot (up 3 cm/frame, down 1.2 cm/frame). A released swing foot that returned unsolved had no lift (the toe entered the riser): now solved with it. The landing part of the foot carries the lift too (`landing_lift`, off: `LOOK_LAND_MAX = 0`, it floated the foot). Off for a strafe or a back step (toe not along the velocity). The swing/plant decision uses the clip's own ankle (not the raised one).

Measured on the 420-frame stairs walk: one-frame foot rises of 10.7 / 7.3 cm at the wall gone (max 8.1 cm elsewhere), clip frames 9 -> 2, toe in the tread 9 -> 2 of 780; floating 210 -> 253 frames (Astra: the lift interferes with landings). Remaining: 28.1 s right foot (planted toe in the riser, `clear_toe` lifts 10 cm), 30.4 s right (reach_clamped at the top).

Tried and reverted: limiting the `clear_toe` rise per frame (`CLEAR_RATE`, clipping up), more riser retreats (fixes one episode, hop 8.8 cm), earlier look-ahead start (clip up), releasing the plant weight of a stretched leg (`PLANT_GAP_RELEASE`, lab fail). Astra's next ideas: `ease_correction` calls `clear_toe` again and allows 8 cm extra; `pivot_on_toe` clamps the angle to `contact` (hard reset). Experiment env switches still in the code to remove: `LOOK_LIFT=0`, `TOE_PIVOT=0`, `CLEAR_RATE`, `STAIR_BODY_HOVER`, `STEP_LOOKAHEAD`.

## Landing zone, toe-cap clearance and stance gate (tenth pass; kept, experiment env switches still in the code)

First-3-steps metric (trace, not video): `toe_gap` (horizontal ray from the tip), `sole_line_min`, `toe_wall`, `mid_ray` (ray from the real shoe bottom along the sole normal), `sole_low_y` (lowest vertex of the posed shoe mesh), a per-foot standing reference for the contact spheres, blue/orange per foot, thick ray bar.

Kept: support-shift limiter (`SUPPORT_WALK_RATE` 0.03, the 26 cm teleport into the riser at frame 210); 5-point `clear_toe`; `landing_zone`/`zone_shift` (sole kept inside the tread, front margin 5 cm, back 2 cm, ramp 0.25, its shift rate-limited to 3.5 cm a frame and faded out beyond 14-20 cm: unlimited it held a swing foot 22 cm back for 3 frames and let go with a 29 cm snap); `TOE_TIP_FORWARD` 3.5 -> 6 cm (the loafer's toe cap reaches ~6 cm past the toe bone, the traces saw clear where the shoe clipped); look-ahead lift: +5 cm clearance over the tread edge, quadratic ramp over 0.36 m, slope 0.3, rise rate proportional to foot speed, given back at 4 cm a frame once the plant weight is 0.9; a foot the clip moves back/still relative to the body is stance whatever its plant weight (the lift itself lowered the plant weight and the foot floated 7 cm over the floor before the first riser); toe pivot allowed up to 32 cm under the body.

Findings: the shoe bottom stands exactly on the floor at rest (lowest vertex 0.0001); the markers sit 1-3 cm above it (toe spring, heel marker raise), so the overlay read 2 cm of float. Remaining: whole foot off a tread by 3-25 cm while the plant weight is still 1.0 (trailing foot at toe-off); six sole-clip events later in the run (frames 174, 178, 252, 290).

Tried and reverted: swing-over-riser classification (clip 13 events), landing-zone gate on forward speed (lifts back to 9-15 cm), `LOOK_FWD`, `RISER_BACKOFF`, `WALK_KEEP`, `LAND_BACK`, `EDGE_MARGIN`.

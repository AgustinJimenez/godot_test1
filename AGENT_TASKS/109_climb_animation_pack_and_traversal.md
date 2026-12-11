# 109 - Climb animation pack and the rest of the Assassin's Creed / Uncharted traversal

Goal (user, 2026-12-11): items 1-6 below; generate as many animations as possible for each feature (Kimodo, HY-Motion or any other generator), review them
with the video model, implement the features in native C++ (`native/planet_crust/src`, registered in `register_types.cpp`), and add any other locomotion feature
from those games that is missing. Branch `climb-grab`; do not commit gameplay changes to main before the user has played them.

## Features
1. Continuous climbing (hold direction + action: the next hop starts by itself, AC style). First check what holding does today.
2. Gap jumps (a running leap between holds beyond hop reach; arms prepared in the air).
3. Corners (outside and inside) while hanging.
4. Other grabs: pipes, poles, ladders, rounded or narrow edges.
5. Falling and slipping: catch a ledge on the way down, a grip that can give way.
6. Animation quality from generated clips.
7. Other missing locomotion (to check against the game): vault, slide, wall run, roll on landing, cover, rope / zipline, balance beam turns, swing.

## Animation pipeline
- `tools/climb_anims/clips.json`: prompts per feature. `tools/climb_anims/generate.py`: Kimodo text -> BVH -> FBX (Blender) -> preview mp4 (`render_clip.py`) -> VideoChat3 review
  (`tools/video_review/videochat3.py`, needs llama-server stopped). Output in `E:/repo/kimodo/generated/climb/`.
- Kimodo needs its text encoder (Llama-3-8B-Instruct via the ungated NousResearch mirror in `E:/repo/ai_models/llama3_nous` + the two McGill LLM2Vec adapters in the HF cache). The gated meta-llama repo is not
  available; the mirror is the same weights.
- HY-Motion 1.0 is at `E:/repo/HY-Motion-1.0` (own `.venv`, weights in `ckpts/`; the Lite model: the standard one lists 26 GB VRAM, the 4090 has 24).
- Generated clips are body motion only (no wall contact): the hands are placed by the existing IK on top; the clip supplies the weight shift, the legs and the timing.

## State (2026-12-11, end of the first night)
Done and checked in the labs (all on `climb-grab`, not played live by the user yet):
- [x] 1 Continuous climbing (action key held repeats hops): `climb_tall_wall_lab` hold phase.
- [x] 2 Gap leaps: `PlayerClimb._try_gap_leap`, `climb_tall_wall_lab --gaps`; plays the generated HY leap clips.
- [x] 3 Corners (outside / inside): native `find_corner`, `climb_corner_lab`.
- [x] 4 Other grabs: ladders (`ClimbLadder`, `climb_wall_lab --ladder`) and poles / pipes (`State.POLE`, native `find_pole`, `climb_vault_lab --pole-check`); ropes (`ClimbRope`, the pole code with the rope clip); rounded edges NOT done.
- [x] 5 Falling and slipping: native `ClimbGripNative` (slip, fall, recovery; off by default); the generated slip / fall-catch clips exist (HY_SlipOneHand, SlipFall, FallCatch) but are not yet played by the climb.
- [x] 6 Generated animations: Kimodo (21, weak for climbing: unused) and HY-Motion (82: 41 prompts x 2); 31 clips rated usable; the climb plays the leap and vault ones.
- [x] 7 Other locomotion: vaulting (`State.VAULT`), sliding (`State.SLIDE`), wall running (`State.WALLRUN`, native `find_run_wall`), poles (`State.POLE`), landing roll (`Player._update_landing_roll`): all with lab checks. hard landing standing still (HY_HardLand). zipline (`ClimbZipline`, `State.ZIP`). NOT done: balance beam turns, cover, rounded edges, the slip clips (a clip over the hang would undo the hands' IK), under-obstacle slides (not tested).
- Native C++ (`native/planet_crust/src`): ClimbProbeNative (find, follow, find_below, ground_within, find_next, find_corner, find_vault), ClimbGripNative; both precisions rebuilt.
Next: play the slip / fall-catch / pull-up / hang clips in the climb states; slide + wall run states; poles; HY-Motion variants for more prompts (seeds s1 are installed, unrated); the user's live test of everything.

## State, later the same night
Added since: ropes, ziplines, hard landing, reviewed clips on the character (reel), a second HY-Motion pack with automatic picking (`pick_best.py`), rounded edges (pipes), the slip clip as the hang's body animation, climb-down clips by reversal, `flatten_y` for climbing clips.
Still open: cover; balance-beam turns; the state machines (hop, vault, wall run, pole, zip, slide, grip use) are GDScript, only the probes (edge, corner, vault, run wall, pole) and the grip store are native C++; the generated wall / hang / shimmy / climb-down clips are in the catalog but the climb plays only the leap, vault, wall run, slide, pole / rope, fall-catch, slip, hard-landing and zipline ones; the video model is a lenient and mostly negative judge here; none of it has been played live.
- Balance-beam turns: tried a pivot on the spot in `PlayerBalance` and reverted it: the player controller keeps the body facing the camera heading while a direction is held (`_catch_up_body_yaw`), so a reversed direction is a backpedal and turning is turning the camera; a pivot fights that (the body settled at 70 degrees). The slow walk and the arms out already apply both ways on a beam.
- Cover done (`State.COVER`, native `find_cover`, `climb_vault_lab --cover-check`), so the open list is: the state machines are GDScript by the project rule, the generated wall / hang / shimmy clips are catalogued but not played, nothing played live.

## Video reviews of the beam pivot and the zipline (second pass)

- **Beam pivot** (`climb_balance_lab -- --balance-check --beam-turn --balance-shots`, recorded with `--write-movie`): VideoChat3 only says "turns around and walks back along the beam" and sees no problem (it is lenient: it
  lists no problems for most clips). A contact sheet of the pivot, read by hand, shows the body standing on the beam with the arms out and turning from facing away through side-on to facing the camera, the feet
  shuffling in place; no sliding, no fall. The numbers agree (`BEAM_TURN_CHECK`: 180 deg at 140 deg/s, 0.06 m drift). Not seen yet: a foot clip made for turning on a beam (the foot IK steps it).
- **Zipline** (`climb_vault_lab -- --zip-check` recording): VideoChat3 says both hands are on the cable, the body hangs below it facing along it, it lets go and lands, "no visual problems"; the contact sheet shows the
  same (hands up on the cable, legs dangling, then a landing). Confirmed by eye as well as by the model.
- **Slip** (`climb_corner_lab -- --grip-check --seed=7 --video`, recorded with the current code): VideoChat3 sees a slip, a swing and a kick, but then says the hand "takes hold of the ledge again": wrong, this check's
  grip also gives out and the character falls and lands (the contact sheet shows it). A dense sheet around the slip (5 frames/s) shows the designed slip: the body tilts, one hand lifts off the ledge, the head dips, it
  recovers upright holding both hands, and the grip then gives out (arms drop to the sides, it falls and crouches on landing). Confirmed by eye; the model's "takes hold again" is not.
- **Gap leap** (`climb_tall_wall_lab -- --tall-check --human --gaps --video`, 19.7 s): the contact sheet shows the character launching off a hold, flying with the arms reaching up and catching the next hold with a hand,
  five times, then mantling onto the top. The model answered each of the prompt's own questions with a statement (including the problems it was asked to look for: "passes through the wall", "floats"), so its answer
  carries no information; do not ask it leading questions. The by-eye verdict is the one that counts.

## Pack 3 (2026-12-11): beam, cover, ledge, bars, zipline, rope, drops

HY-Motion 1.0 Lite, 38 prompts x 4 seeds (`E:\repo\HY-Motion-1.0\prompts3\pack3.json`, names in `prompts_names_pack3.json`; 152 clips, 100 % success, about 8 min on the 4090). `hy_pack.py pack3`, `pick_best.py pack3`
(17 of the 38 picks flagged BAD: lying, flipping or collapsing clips: wall kick, monkey bars A, bar swing / release, ledge walk B, cover sidle / vault, ladder top out / in, ledge lower, pole swing jump, crawl under, zip
release, sneak walk, jump to pole, grab ledge low) and `install_pack.py pack3` (all 152 json in `assets/animation/gvhmr_pack/json`, catalog 214 -> 366 entries). Rated `usable` after reading stick strips of every
pick by eye (the video model is too lenient to rely on): HY_BeamWalk_s2, BeamIdle_s3, BeamTurnA_s1, BeamTurnB_s0, BeamSidestep_s1, BeamWobble_s3, CoverIdle_s1, CoverPeek_s1, LedgeWalkA_s3, SidleWall_s0,
RopeSwing_s2, ZipHang_s3, MonkeyBarsB_s3, StumbleCatch_s2 (the pole slide starts high and drops: unrated). On the character (`hy_clip_reel`, `PLAYER_GVHMR_PACK=1`): all of them load and animate; the zip hang reads as
a body hanging by both arms from a cable with the legs tucked. `gvhmr_library_check` PASS (cover clips have hips at 0.27 m crouched, the monkey bars hang at 2.5 m: both allowed by name).
- Used in the game now: `HY_ZipHang_s3` is the hang of the zipline ride (the hang idle without it). `zip-check` passes.
- Catalogued, not played yet: the beam clips (the beam walk is the locomotion's: a clip swapped under it needs a live look first; the pivot is code + foot IK), cover idle / peek (the cover state is the crouch walk),
  ledge walk, wall sidle (no state for them yet), monkey bars (no bar state), rope swing (no swing), stumble catch (no state).
- **Cover idle clip tried and dropped:** `HY_CoverIdle_s1` played over the cover state's crouch idle looked wrong on the character (a deep squat, then a bent-over lean with one arm raised); the cover keeps the crouch locomotion.
  The clip stays catalogued (usable by the stick strip, not by the character). Same for the monkey bars clip (`HY_MonkeyBarsB_s3`: the body tilts nearly flat while moving).

## Kimodo pack 4 (2026-12-11): the same features as HY pack 3, tried with the second generator

`tools/climb_anims/clips_pack4.json` (12 prompts: beam walk / turn / wobble, ledge sidle, bar traverse / release, rope swing, cover peek, stumble catch, wall jump, ladder top out, drop and land), generated with
`generate.py --manifest ... --no-render` (Kimodo-SOMA-RP-v1.1, the text-encoder service was unreachable and Kimodo fell back to its local LLM2Vec encoder: about 45 s a clip, 9 min in all), converted with
`soma_bvh_to_json.py` and read as stick strips. Verdict: Kimodo returns mostly near-standing poses for these prompts (bar traverse, ledge sidle, rope swing, ladder top out, wall jump hardly move; the hands never go
overhead); only stumble catch, beam walk, beam wobble and the jump-like clips (bar release, drop and land) show real motion. HY-Motion pack 3 was clearly better for every one of these features, so none of the Kimodo
clips were added to the catalog (their BVH / FBX are in `E:\repo\kimodo\generated\climb`). Kimodo stays the choice for plain walking-style motion; the climbing-specific ones come from HY-Motion.

## Stumble catch: what the beam does now (2026-12-11)

`climb_balance_lab -- --balance-check --beam-push` walks onto the beam, then holds the sideways key for 1.5 s: the player FELL (lowest y 0.00), i.e. the ledge-safety clamp (`Player.ledge_safety_enabled`, `_ledge_commit`) lets a held
direction commit to walking off, and nothing catches or recovers the body at the edge. So a stumble catch (a near-fall on the edge, arms flailing, a step back or a drop) is a real missing feature, not covered by the
existing code. Open design choice: automatic (the body recovers when the push is short, falls when it is held, the commit time on a beam longer than on a floor edge) or on a key. The generated clips for it are
`HY_BeamWobble_s3` and `HY_StumbleCatch_s2` (pack 3, rated usable on the stick strips; not tried on the character).

- **Built (the same day):** the edge catch above is `PlayerBalance`'s: pushing toward the void off a beam is fought for 0.5 s (arms flailing, the walk collapsing), then it commits and falls; a short push is caught. Labs
  `--beam-push` and `--beam-push --short` pass; all other labs print the same results. The ledge safety was not the mechanism (it only holds back drops above `ledge_short_fall_height`).

## VideoChat3 on the newer recordings with a neutral prompt (2026-12-11)

Prompt: "Describe, in order and with times, what the 3D game character does ... Only describe what you can see." (no leading questions). Against what the recordings really show: beam walk "jumps up and down, lands back on
the platform" (wrong: it walks along a beam, arms out); hold-wall climb "jumps up and starts climbing the wall" (right, then "jumps off and lands": the mantle and landing); rope swing "jumping in the air, falls and spins,
stands up" (partly: the swing and the landing, not the rope); monkey bars "jumping up and down" (wrong: it hangs and moves along the bar); ledge walk "walking on a platform, holding his arms out" (the walk, not the wall or the
arms); beam pivot "dances around" (wrong: a 180 degree pivot). The model reads motion as jumping or dancing and names none of the climbing props. Its answers are not evidence for or against a clip; the contact
sheets are. A bigger video model (or frame-by-frame image review with a vision model) is what a real check of these would need.

## Audit of what is still script in the hand IK (2026-12-11)

`actors/player/climb/hand_hold_ik_modifier.gd`: 3445 lines, 104 functions (3171 lines of function bodies). Already native and called from the script: the hand's skin and the contact / clipping search (`HandContactNative`),
the finger and hand poses (`HandPoseNative`, `ThumbPoseNative`), the grip logic steps (`GripLogicNative`: spread, closing, joint refinement, thumb hinge). About 250 lines are plain reference copies of those natives
(`*_script`: `skinned_finger_script`, `_skin_clip_pairs_script`, `_relax_hand_script`, `_thumb_to_surface_script`), kept for the labs' native-vs-script comparison. What is really still script is the orchestration
with state: `_modify` (94, the per-frame entry), `_close_thumb` (161), `_grip_fingers` (151), `_add_metacarpals` (136), `_refine_joints` (115, with a native step already), `_refine_closures` (71), `_best_elbow` (57, the arm's
elbow search), `_relieve_fist` (57), `_lean_spine` (40), `_thumb_step` (37), `_relax_hand` (36). A port would be: the elbow search and the per-frame entry first (pure maths over the shoulders and targets, checkable
with the climb labs' hand-error numbers), then the grip orchestration against `hand_grab_lab --native-check` and the climb labs' finger / palm checks. Not started: it needs a session of its own and the grab labs' numbers as the gate.
- **Correction to the audit:** `_best_elbow` (the elbow search, 57 lines) only runs when `arm_limits` is on (`_reach(..., limited)`): the climb's modifier leaves it off (default false); only the held-item hands
  (`player_item_hands.gd:792`) turn it on. It is a held-item feature, not a climbing one, so a port of it is gated by the item-hand labs, not the climb labs. For the climb the unported script is the grip orchestration
  (`_modify`, `_close_thumb`, `_grip_fingers`, `_add_metacarpals`, `_refine_joints` / `_refine_closures`), gated by `hand_grab_lab --native-check` and the climb labs' hand and finger numbers.

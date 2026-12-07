# 108 - Hand grip and item animation (pick up, hold, eat, throw, swing, put away)

Started 2026-12-06 from the user's goal: "the character must be able to grab items (stone, apple, medikit, metal bar) with correct animation
and IK, and hold them with animations, maybe hit / throw animations, first person view can give a good view of the hands, make sure there's
no clipping". It grew into a long task: finger grip, real-skin clipping measurement, snap-free transitions. **Nothing is committed** (the user
has not asked). Everything below is on disk, mostly untracked (`actors/player/items/`, `items/*.tres`, `assets/models/items/`,
`tests/manual/items/`, `tools/blender/items/`) plus edits to `hand_hold_ik_modifier.gd`, `player_body.gd`, `item.gd`.
The earlier part of the same session (limp ragdoll, ledge feet, first-person climbing, first item reach / throw) is in
`104_items_hands_and_limp_ragdoll.md`; this file is the consolidated record of the hand / item work and what is still open.

Rules that applied (memory): never commit unless asked; stage explicit paths only; windowed visual runs on the second monitor in the
background (`--screen 1 --windowed`), one Godot lab at a time; kill only Godot PIDs I started (by command line), never by image name (the
user's editor is a Godot process); runtime code for humans in native C++ (this hand code is GDScript for iteration, see "Open"); keep tools
in the repo (a PC crash on 2026-12-06 wiped nothing in the repo, scratchpad scripts are not safe).

## State in one paragraph

Items: apple, medikit, stone, metal bar (Blender-built .glb + `items/*.tres`). The right hand reaches an item (IK, hip hinge / squat),
takes it, the **fingers close round it** (finger grip solver, thumb solver, palm roll), it is carried in a per-item pose (apple, stone in
front of the chest palm up; bar in front of the hip, thumb up; medikit hanging by its handle at the side), and can be thrown, swung, eaten /
used, stowed. Measured on the real skinned hand mesh: at most about 2 mm of skin inside the item, every finger within a few mm, joints inside human
limits, closing in about half a second with no jerk, no snap at the grab. **Not established:** that it looks realistic. The user must judge
(no reviewer I have can: see "Reviewers"). Open items are at the end.

## Files and what they do

- `actors/player/items/player_item_hands.gd` (new, `PlayerItemHands`, a child of the Player): the state machine. `enum Mode { IDLE, REACH,
  RETURN, WINDUP, SWING, FOLLOW, EAT, STRIKE, STOW, CLIP_THROW, CLIP_SWING, CLIP_EAT }`. Public: `pick_up(pickup)`, `throw_carried()`,
  `swing_carried()`, `use_carried()`, `stow_carried()`, `carried`, signals `grabbed / thrown / used / struck / finished`. `_aim_hand(point,
  weight)` is the single place that sets the modifier (target, palm roll, elbow, hand aim, lean, squat). `_update_grip()` (every physics frame)
  gives the modifier the grip geometry from the item's displayed model.
- `actors/player/climb/hand_hold_ik_modifier.gd` (`PlayerHandHoldIKModifier`, a `SkeletonModifier3D`, the instance the hands make is its own;
  the climb has another): two-bone arm IK + hip hinge lean + squat (`hips_drop`, `foot_targets`) + **palm roll / hand aim / elbow pole** + **finger
  grip** (`_grip_fingers`, `_thumb_to_surface`) + records for the labs (`debug_*`, `anim_wrist / anim_elbow / anim_shoulder`).
- `actors/player/player_body.gd`: `_fit_palm_held_model` (item placement from the palm frame, `held_fit` 3), `ensure_clip`, `_flatten_hips_travel`.
- `items/item.gd`: the data (`grip_radius`, `grip_axis`, `grip_down`, `grip_half_length`, `grip_tilt_degrees`, `carry_pose`, `held_*`, `held_fit`
  0 manual / 1 firearm / 2 staff / 3 palm). `items/{apple,stone,metal_bar,medikit}.tres`. `components/item_pickup.gd`, `levels/props/item_pickup.tscn`.
- `assets/models/items/*.glb`, `tools/blender/items/make_items.py` (run offline: `blender -b -P tools/blender/items/make_items.py`).
- Labs: `tests/manual/items/item_lab.{gd,tscn}` (whole interaction), `hand_grab_lab.{gd,tscn}` (the hand and the fingers), `item_preview.*`.
- `tools/video_review/videochat3.py` (video model reviewer, see "Reviewers").

## How to run the labs (stock engine, headless unless noted)

`G=/e/Godot/4.7.2/Godot_v4.7.2-stable_win64_console.exe`, from the repo root.
- `$G --headless --fixed-fps 60 --path . res://tests/manual/items/item_lab.tscn -- --item-check` -> `ITEM_CHECK PASS/FAIL`, plus `ARM_JUMPS`
  (IK wrist / elbow frame-to-frame moves), `FINAL_JUMPS` (hand / forearm after every modifier, authored clips included), `EAT_WRIST_TO_HEAD`.
  Add `--third --side` windowed with `--write-movie out.avi` for a recording (side camera).
- `$G --headless --fixed-fps 60 --path . res://tests/manual/items/hand_grab_lab.tscn -- --grab-check` -> `GRAB_CHECK PASS/FAIL` with, per item:
  `SKIN(min, inside, near; per finger)`, `body_clear` (item against legs and torso), `flex_*` (finger joint angles), `palm`, `clip_*`, gaps.
  `--items=apple,stone`, `--no-grip` (before / after), `--skin-radii` (prints the hand's true thickness), `--skin-calibrate`, `--inspect`.
- Interactive (F6 in the editor, no flag): **G** grab, **E** eat / use, **R** reset, **1-4** item, **F** grip on/off, **C** camera follow,
  **H** text, **B** draw the hand skeleton as the IK leaves it, **M** hide the skin; mouse drag orbits, wheel zooms.
- `--auto-demo [--eat] [--clips [--clip-speed=0.15]] [--bones] [--hide-skin] [--view-scale=0.5] [--spike-debug]` (`--clips`: the stone is swung and the apple thrown by the authored clips, `CLIP_STEP` lines print the hand and hips relative to the player per frame): cycles the four items (spawn, G, hold) and prints
  `GRAB_DEMO` with `max_curl_step`, `max_curl_jerk`, `max_arm_step`. Windowed + `--write-movie` for a video. `--grab-shots --shot-dir=` saves four views per item.
- Other checks that must stay green: `foot_ik_v2_lab` (`STUN_RESULT`, `HIT_RESULT`, `DUMMY_RESULT`), `climb_lab` `CLIMB_CHECK`, `WALL_CHECK`,
  `limp_check` `LIMP_RESULT` (see 104).

## Latest numbers (2026-12-06, after the last edit that was run)

- `GRAB_CHECK PASS`. Real skin vs item (deepest vertex inside): apple -1.6 mm (8 vertices), stone -1.7 (5), bar -1.9 (8), medikit +0.1 (0). Nearest
  vertex per finger 1.5-7 mm (medikit middle finger 9 mm: a thin handle, the finger cannot curl further inside human limits). Palm resting on the item.
  Body clearance >= 56 mm (medikit against the thigh). Joints: knuckle <= 100 / 105, middle <= 115 degrees.
- Smoothness: curl applied to the bones changes <= 0.06 per frame (apple / stone), jerk < 0.01; the grip closes over ~0.5 s.
- `ITEM_CHECK PASS` (torso budget 16 frames, deepest 5 cm; today 13 frames <= 4 cm: forearm at the start of the return after the stone swing,
  item low against the torso in the floor squat).
- Arm steps per frame (IK wrist / elbow relative to the player): table pickup 46 mm, strike 179 (a 0.12 s whip, intended), stow 83, floor pickup
  reach 77, stand-up 49. The grab itself: 35-41 mm (it was 437 then 516 mm: see "Snap").

## What was built, in order, and why (so it is not re-derived)

1. **Items and the first reach** (104): models, `.tres`, reach with two-bone IK, hip hinge lean (reach error 0.003 cm at table height), squat for floor items,
   walk-up (`_approach`), carry pose, throw (authored `OverhandThrow`, released at the clip's contact point from `_stand_eye()`), swing (authored `Melee_Hook`
   for items with `held_fit` 0, IK strike in first person for the bar), eat, stow.
2. **Authored clips** from the UAL packs (`ensure_clip` retargets on demand): `OverhandThrow`, `Melee_Hook` in use. `PickUp_Table` exists but moves
   **both** arms: off (`PICKUP_CLIP_ENABLED := false`), a one-handed pickup moves only the right. `Consume` is a **left-handed** eat that swings the right
   arm back (the item in the right hand went behind the back): off (`EAT_CLIP_ENABLED := false`), the IK eat is used. Not wired: `Walk_Carry` (the walk is the
   user's Mixamo pick, a carry walk would touch the foot IK; the IK carry walks with 0 clipping frames), `Sword_Idle`, `Pistol_Idle`, `Idle_Shield`, `Interact`.
3. **Carry pose bugs**: the carried hand followed the look pitch (looking down at a table pulled the hand into the table) and the "upright eye" was 0.27 m
   behind the body. Now `_carry_point()` uses `_stand_eye()` (rest-pose head, up 0.06, forward 0.08) and a damped pitch; per-item `carry_pose`: 0 chest (palm up),
   1 side (arm hangs, 0.45 m out because the idle stance has the legs apart, fingers point down and slightly out), 2 stick (in front of the hip, palm to the
   body, thumb up). Elbow pole: `elbow_out` / `elbow_pull` (hanging arm: elbow goes back), eating: `EAT_ELBOW_OUT` 0.4 (not a "chicken wing").
4. **Palm roll / hand aim** (`palm_roll`, `palm_facing`, `hand_aim`): turn the hand about the forearm (or about the wrist for a full aim) so the palm faces up
   / to the body. The roll is shared with the forearm (`FOREARM_TWIST` 0.5): all of it at the wrist joint collapsed the skin ("deformed" fist).
5. **Finger grip** (`_grip_fingers`): each finger bends about its own axis (finger direction x palm normal) over its three joints; a bisection on forward
   kinematics finds the curl at which the finger's skin (`FINGER_RADIUS` + `GRIP_SKIN`) touches the item (ball, or cylinder when `grip_axis_local` is set),
   three sample points per phalanx. A finger already inside opens out (`GRIP_OPEN`). Per-joint human caps (`MAX_FLEXION` 100 / 115 / 95 degrees, `_joint_angle`).
   The curl follows the wanted curl (`GRIP_RATE` 10/s) and the grip weight ramps over 0.8 of the return: closing takes ~0.5 s.
6. **Thumb**: FABRIK (14 passes, tip on the item's surface, every joint and the middle of every bone pushed out of the item), each bone then turned to point at
   the next joint, joints smoothed in the hand's frame. **This rig's thumb has 3 bones, no leaf**: the tip is a virtual point past the last joint along the
   last bone's own rest direction (`_virtual_tip`), not collinear with the bone before. CCD and a coordinate descent over angles were tried and failed (did
   nothing / clipped).
7. **Item placement from the palm** (`palm_frame_rest`, `_fit_palm_held_model`, `held_fit` 3): the palm frame (surface, normal, fingers, bend axis) from the rest pose, in
   the hand bone's frame. The item's grip line (`held_grip_point` along `grip_axis`) lies across the palm; `grip_down` maps to the fingers; `grip_tilt_degrees`
   turns the shaft diagonally (bar 28 degrees: 25-30 best, 35+ loses the thumb, a bar straight across the palm crosses the thumb's pad). Apple / stone (held_fit 0)
   have hand-set `held_position`: apple (-0.044, 0.088, 0.030), stone (-0.046, 0.077, 0.032), close to the knuckles so the fingers can reach within human limits;
   `PALM_SHIFT` 0.02, `PALM_SKIN` 0.018 (palm ridge, measured). **Do not tune a position by the finger gaps alone**: a position that passed the bone-line numbers had
   the apple 4 cm out on the fingertips.
8. **The hand's real skin measured** (the user asked: "is there a way to measure the distance between the finger mesh and the handle mesh?"): the body mesh
   (`male_body`, one ArrayMesh, 14517 vertices, 4 weights, skin of 52 binds) is skinned on the CPU for the 1777 vertices weighted >= 0.5 to the right hand's bones:
   `sum(w * final_bone_pose * bind_pose * v)` in skeleton space, final pose from `Skeleton3D.skeleton_updated` (after the IK modifiers). Calibrated: skinning with the
   rest pose returns the vertices (0.1 mm). Each vertex against the item's shape. This found what the bone lines hid (bar skin up to 6.6 mm inside; the true skin is
   thicker: median 8-14 mm, p90 11-20 mm per finger, the palm rises to 23 mm at the thenar and finger bases). `FINGER_RADIUS` now index / middle 11.5, ring 11, pinky 9.5,
   thumb 15 mm. The pass criteria of `--grab-check` are on this measurement (min >= -2 mm, each finger <= 10 mm); bone-line gaps are diagnostics only.

## Bugs found, root causes (read before touching the arm code)

- **A script reads the animation's pose, or the last frame's final pose, not the IK result.** `skeleton.get_bone_global_pose` from `_physics_process` /
  a lab gives the pose before this frame's IK (or the last frame's final pose, the IK's own result included). Use `modifier.debug_wrist / debug_bones` (the pass records
  its own), `Skeleton3D.skeleton_updated` for the final pose, and `modifier.anim_wrist / anim_elbow / anim_shoulder` (recorded at the **start** of the pass, before
  anything is changed) for the animation alone. Reading the bones as "the animation" while the IK is on made the arm chase its own output (the eat dragged the arm behind the back).
- **The snap at the grab** (user: "as soon as he grabs the item, he snaps back to idle position, there's not a blend"): measured 437 then 516 mm between two frames. Four causes:
  `_wrist_world()` read the animation's bone (the idle hand) as where the return should start; `_begin()` set the IK weight to 0 for a frame; `_from` was the wrist but
  `_aim_hand` takes the palm's middle (7.5 cm pull back, `_palm_point_world()`); the palm roll / elbow pose / hand aim of a low carry switched on in one frame (`_roll_blend`,
  `_elbow_blend`, `BLEND_RATE`). Also `_aim_hand` never lets the weight fall below a share of `_weight_at_begin` that fades over 0.3 s.
- **The root of the family of pops: the IK weight only blended the hand's target, not the elbow.** The elbow went to the IK solution as soon as the weight was above 0 and back to the
  animation's elbow at 0: 0.27 m in one frame every time the IK took over or let go. `_reach` now blends the middle joint with the animation's by the same weight (knees too).
  All the 266-271 mm single-frame pops (every reach start, every return start) went.
- **Authored clips**: the IK carry pose used to be cut off at the clip start (hand jumped 0.45-0.9 m). Now the IK arm glides to where the clip has the hand over `CLIP_HANDOVER`
  (0.25 s) and **follows the clip's hand and elbow for the whole clip** (never lets go mid-clip), and at the clip's end hands over to the carry pose through RETURN
  (`CLIP_RETURN_SLOWDOWN`). The lab's torso test skips the clips' own arm and the eat (the hand is at the face).
- **Floor pickup** bent the torso up to 75 degrees in a quarter second (86-131 mm / frame): `LOW_PICKUP_SLOWDOWN` 1.8 (reach, return, squat, grip ramp).
- Clip swing / throw starting in first person put the eye into the table (the bar swings with the IK strike in first person: `held_fit == 0 or first person` for `can_swing`).
- The first-person bar swing, the throw released from the camera (hip height when the head dips in the clip: now `_stand_eye()`), the mouse captured by the player in the lab,
  the player taking the current camera in the lab, `Skin` bind index vs bone index: details are in the code comments.
- Eat target: `_eye()` is the camera socket (23 cm in front of the head bone, 15 cm below the assumed place): in third person the mouth target hung in the air (wrist 0.34 m from the head).
  Third person now uses `_stand_eye()` (head based), first person keeps the camera-based point (hand stays in view).
- Medikit "standing on its end" on the pedestal was a misreading: the lab's side camera for low carries looks along its width. It is upright.

## Reviewers (what was tried, what they are worth)

- Contact sheets + Qwen3.5-9B (llama-server, `tools/video_review/review.py`, port 8099): noisy, contradicts itself; for the item holds it answered HOLDING for everything.
- **VideoChat3-4B**, a model that takes the video itself (`tools/video_review/videochat3.py`): runs in the WanGP venv (`E:/repo/wan2.1gp/.venv`), needs ~8 GB (stop llama-server first). It
  **must run offline and pinned** to revision `37fa901e...` (`HF_HUB_OFFLINE=1`, `cache_dir=E:/repo/ai_models/transformers`): the first run without that moved `refs/main` of the model cache
  to a newer upstream revision and started an 8 GB download (stopped; the ref, the `.incomplete` blobs and the new snapshot / modules folders were removed; if `refs/main` is not
  `37fa901e...` set it back). Verdict: it describes motion and the apple fine but invents actions and answers every yes/no with "natural, no clipping". A neutral A/B (same four
  holds, grip on and off, "HOLDING or FLOATING?") gave HOLDING for the grip-off apple and stone too: **it cannot tell a grip from no grip**. The grip-off hand already curls round an item in the palm.
- So the evidence is: the lab numbers (real-skin distances, joint angles, arm steps), the skeleton overlay (B / `--bones`), and frames. Realism itself is the user's call.

## Open / next

1. **Realism is unconfirmed.** The user said the fingers looked deformed (fixed: radii, thumb, wrist twist), that the grab snapped (fixed) and asked why the item went behind the back with the
   other arm raised (the `Consume` clip, fixed by using the IK eat). Ask for the next thing that looks wrong with the lab (F6, G, E, 1-4, B, M).
2. **Eat (done, looked at from the front 2026-12-06):** the target is from the head (third person), the elbow stays low (`EAT_ELBOW_OUT` 0.4, blended), the eat takes 1.1 s
   (`EAT_TIME`) and after the bite the arm settles to where the animation has it (`_animation_palm_point()`) over the second half instead of dropping in 0.1 s. Arm step 79-88 mm per frame
   (was 132-137). Frames: `E:/Temp/claude/ikvideo/eat3/eat_front.png` (`--auto-demo --eat --view-scale=2.2`). The apple comes up from the chest, the hand reaches the mouth / chin, the arm lowers.
2b. **Authored swing / throw clips: explained and one glitch fixed (2026-12-06).** (a) The 100-800 mm per frame hand steps inside `Melee_Hook` / `OverhandThrow` are the clips' own speed, not a
   discontinuity: played at `--clip-speed=0.15` (`hand_grab_lab --auto-demo --clips --clip-speed=0.15`) the steps scale down by the speed ratio (815 -> 101 mm) and the strike is continuous; the swing's
   strike moves the hand ~0.8 m inside two frames of its 30 fps data (at 1.3x speed and 60 fps that is a visible snap by design: slow the swing, `SWING_CLIP` speed 1.3 in `swing_carried`, if it
   looks too violent). (b) **Real glitch, fixed:** the first displayed frame of a clip showed the clip's last pose (a 1 m pop) because `ensure_clip` retargets the clip in the frame the swing starts and adding
   an animation to the library resets the pose for one frame (it moved to the first pickup when the retarget was done there: the first-person eye was inside the table for one frame). The two clips are now
   retargeted `PREWARM_FRAME` (20) physics frames after the player spawns. After it: swing first frames 11, 0, 21, 20 mm. `item_lab`'s first swing frame still reads ~440 mm: the lab teleports the player on that
   frame (the measure is relative to the player).
3. First person: the carry height is 0.30 m below the eye (in view), the eat keeps the hand in view; the bar swings with the IK strike. Not re-recorded in first person after the grip /
   snap work: do it (`item_lab --item-check --item-shots`, the camera-vs-geometry check is in `item_lab`).
4. The medikit's middle finger is 9 mm from the handle; the bar and medikit have no grip tilt / hand aim variants for first person; the authored clips (`Melee_Hook`, `OverhandThrow`) are not
   checked for finger grip while the arm follows them (the grip stays closed: `grip_weight` is on in every mode except REACH).
5. Hand grip code is GDScript; the humans rule says runtime code for humans is native C++ (like `foot_ik_modifier_native.cpp`): port the modifier's grip / thumb / pose blending
   once the behaviour is accepted (the labs are the spec).
6. Sleeve cloth against the hand / item is only checked by eye (cloth is simulated, its vertices are not a skinning result).
7. Needs the user: Mixamo pick-up / carry clips for the floor pickup, medikit carry, stow (no clip in the packs); `Walk_Carry` wiring decision.
8. Housekeeping: nothing is committed; the long uncommitted list should be staged by explicit paths when the user asks (never `git add -A`).

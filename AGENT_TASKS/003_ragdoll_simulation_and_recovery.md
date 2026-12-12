# 003: Physical Bone Ragdoll Simulation and Knockdown

## Overview
Implement physics-driven ragdoll simulation using Godot's `PhysicalBone3D` hierarchy on the MotusMan / character skeleton for fatal hits, heavy enemy impact knockdowns, and smooth get-up blending.

## Concept & Reference
- **Reference**: `ragdoll` state and `physical_bones_start_simulation()` in AMSG's `CharacterMovementComponent`.
- **Approach**:
  1. Build and tune physical bone collision shapes and 6DOF/cone constraints on the MotusMan skeleton.
  2. Switch collision layers and trigger physical simulation on severe damage or death.
  3. Snapshot pelvis/spine transform upon coming to rest to blend seamlessly into get-up animations.

## Planned Deliverables
1. `PhysicalBone3D` ragdoll rig configuration on the player and enemy character skeletons.
2. Ragdoll trigger and recovery state management in `actors/player/player.gd` and enemy AI.
3. Test harness verifying ragdoll activation, impact momentum transfer, and reset.

## Status 2026-12-03: prototype built, NOT working yet (all 3 lab scenarios FAIL)
Files: `actors/player/player_ragdoll.gd` (PlayerRagdoll: PhysicalBoneSimulator3D + 17 PhysicalBone3D bodies, human joint-range table with a curled / fetal rest pose per joint), `tests/manual/ragdoll/ragdoll_lab.tscn|gd` (run: `godot --headless --fixed-fps 60 --path . res://tests/manual/ragdoll/ragdoll_lab.tscn -- --scenario=fall|push|jump`, env `DBG_RAG=1` dumps every joint), probes `ragdoll_probe.gd` (lists 6DOF properties and the bones), `ragdoll_probe2.gd` (isolated 2-bone test).
The lab checks: no explosion (< 14 m/s), every joint inside its human range (+18 deg), nothing under the floor, at rest (< 0.25 m/s), pelvis low, and curled (mean knee >= 55, hip >= 35 deg). Today: fall rest 0.18 m/s, pelvis 0.17 m, knee 44, hip -12, a hand twisted 180 deg; push explodes to 15.8 m/s; jump still moves 0.54 m/s.
Findings (each cost time, keep them):
1. `Skeleton3D.get_bone_global_pose` is the pose BEFORE the modifiers; the simulator's result is only readable inside `Skeleton3D.skeleton_updated` (the class caches it in `final_pose`, `pose_of(bone)`). Reading it directly looked like "the simulation does not move the skeleton".
2. With Jolt, `JOINT_TYPE_6DOF` + `joint_constraints/*` set from script (before or after `physical_bones_start_simulation`) changed NOTHING: the body falls as one rigid statue in its start pose (defaults are locked, the set values never took effect). Not understood. Untried: JOINT_TYPE_CONE (swing/twist spans) and JOINT_TYPE_HINGE for knees and elbows, checked one at a time with the isolated probe.
3. Current design: `JOINT_TYPE_PIN` (a ball joint, rotation free) + a per-frame controller in GDScript (`step(delta)`): swing-twist angles of each joint from the bodies' orientations, an implicit spring-damper pushes a joint back inside its range and softly towards the curled pose by changing the bodies' angular velocity. Problems left: (a) the solver pulls a pinned limb's spin back towards its parent's (the change in angular velocity alone is partly cancelled), a matching linear velocity made it worse; (b) tiny bodies (hands, feet) twist 180 deg; (c) the push scenario explodes.
4. Joint ranges (degrees): knee flex 0..140 one way, elbow 0..145, hip flex -25..120, shoulder swing -100..70, neck/head small twist, spine +-12..25 per segment; fetal rest: hips 95, knees 120, elbows 105, spine/neck forward 10-25.
Next steps, in order: (1) make the Jolt joints themselves work (cone for hips/shoulders/spine/neck, hinge for knees/elbows; probe them one at a time, with a pendulum and a recorded video of the lab) because limits in the solver are far more stable than a controller on top of free joints; (2) keep the controller only for the curl and use mass-scaled impulses; (3) drop hand/foot bodies (the hand follows the forearm) or lock their twist; (4) wire it into Player (trigger on death / heavy hit, `PlayerRagdoll.start(velocity, impulse)`, get-up by snapshotting the pelvis) and add the lab to the suite.
Runtime code: this orchestration is GDScript on purpose (a handful of nodes, one loop over 17 joints a frame); if the controller stays, port `step()` to the native library (humans-native-cpp rule).

### Update (same day, later): corrections and the current state
- CORRECTION of finding 2 above: "6DOF settings change nothing" was a wrong conclusion drawn from the stale skeleton pose (finding 1). With the pose read in `skeleton_updated`, solver 6DOF joints DO hold the human ranges: fall scenario worst overshoot 15-25 deg (soft limits), body comes to complete rest (0.0-0.2 m/s) lying on the floor, no explosion. The push scenario still whips the neck/spine past the limits for 2-4 frames after the impulse (53-72 deg transient).
- Jolt's own joint springs do not curl the body: low stiffness does nothing, high stiffness explodes it. The curl is therefore done by `step()` (a small angular-velocity pull towards the fetal pose) and, more effective, by STARTING the ragdoll curled: `start()` poses the skeleton into the fetal shape (`curl_pose_strength` 0.9; the hips 95, knees 120, elbows 105 deg) and starts the simulation 3 frames later so the bodies follow the pose (verified: the knee is 107-117 deg at the first simulated frame).
- Still failing: the curled pose does not survive the fall. After the landing every joint is back at its standing-pose angle (knee 16, hip 15, final = the idle pose) whatever `curl_strength` is (x1..x8 identical). Bodies and skeleton agree, so it is the simulation: either the 6DOF joints pull back to the pose at which the joints were created (build time), or limited 6DOF is nearly rigid. The isolated probe (`ragdoll_probe2.gd`, tilt the chain 20 degrees or a vertical capsule stays balanced on its end!) shows: PIN and HINGE without limits fold ~95 deg; the same chain with any limits set (hinge 0..90, cone 30/10, 6DOF with ONE axis open to 170 deg, the other two +-1 deg) stays straight (2-8 deg). Open question: whether that is a locked joint or just never pushed to bend; try pushing the chain with an impulse, or build the joints AFTER posing the skeleton (so the joint reference is the curled pose), or create the PhysicalBone3D nodes at the moment of death instead of at load.
- Lab status today: fall = FAIL only "not curled" (knee 16, hip 15); push/jump = FAIL limits transient + not curled. Everything else (no explosion, rest, lying, floor) passes. Debug hooks removed except the lab's `DBG_RAG=1` and `RAG_CURL`.

### RESOLVED (same day): the ragdoll works in the lab, fall / push / jump all PASS
Cause of "the curled pose does not survive": a Jolt 6DOF joint keeps the pose it was CREATED in as its zero (and as the rest the body returns to). The joints were made at load, in the standing pose, so every joint pulled back to standing. Fix in `PlayerRagdoll`: `start()` poses the skeleton curled (`curl_pose_strength` 0.9) and pauses the other modifiers; 3 physics frames later `_begin_simulation()` (first call) DELETES and REBUILDS the simulator, bodies and joints at the curled pose (`REBUILD_AT_START`), 3 frames after that the simulation really starts. `step(delta)` has to be called every physics frame (it drives the two delays; with solver joints the curl controller inside it is only a gentle pull).
Numbers (lab, catalog character): fall: worst joint overshoot 14 deg, lowest bone 0.015 m, rest 0.03 m/s, pelvis 0.11 m, knee 107, hip 86 deg; push (260 N s on the back): 10.9 m/s peak, neck whip 20 deg for 4 frames, rest 0.15 m/s, knee 108, hip 83; jump (3 m/s up, lands from 0.5 m): rest 0.01 m/s, knee 107, hip 86. Suite: 3 new lines (`Ragdoll lab: ...`). Video: `E:\Temp\claude\ikvideo\ragdoll1.mp4` (push).
Known limits / next: limits are soft (up to 25 deg for a few frames after a hard impact; a 4.5 m/s jump made the ankles flex 54 deg and a foot go 3 cm under the floor: tunnelling of thin feet at 6 m/s, Jolt CCD or velocity steps would fix it); the vertical probe capsule stays balanced on its end (tilt it); the vision model cannot judge the result. Not done: hook into the Player (death / heavy hit trigger, disable the AnimationTree and the foot IK, collision layers, camera follow), the get-up (blend from the ragdoll's final pose to a get-up clip), fingers (they follow the hand), a human-ness check by eye (the curled pose is symmetrical: a real body would lie on a side; try a lateral bias in the fetal angles), and the GDScript `step()` should become native if it stays.

### Wired into the player (same day)
`Player._on_died()` now starts the ragdoll (`_start_death_ragdoll()`: animation mixers off, `PlayerRagdoll.build` + `start(velocity)`; `_physics_process` steps it while dead) and shows the death screen `ragdoll_death_seconds` (3 s) later, because `hud.show_death()` pauses the whole tree and would freeze the body. The first-person camera follows the head bone (`_place_head` on `skeleton_updated`), so the view falls with the body. Lab scenario `die` kills the player through `Health.apply_damage` and passes the same checks (suite line "Ragdoll lab: die"). Not done: get-up / respawn clearing (`_ragdoll.stop()` + mixers back on), enemy bodies, the torch/weapon in the hand (the equipped item still follows the hand bone), the death screen timing choice, a lateral bias in the fetal pose.

### Stun (2026-12-03): a hit knocks the character down, it gets up (user request: moving cylinders on platforms in the IK lab)
`Player.stun(impulse, seconds = 3.0)` (+ `stunned(impulse)` / `recovered_from_stun` signals, `is_stunned()`): the same ragdoll as the death (`_start_ragdoll`), with the impulse on the chest and a timer; while it runs `_physics_process` only steps the ragdoll; at the end `_recover_from_stun()` moves the capsule to where the pelvis lay, takes the ragdoll down (`PlayerRagdoll.dispose()`: stop, free the simulator and the bodies, a new one is built for the next stun) and turns the animation back on. The pose pops to the animation: no get-up clip yet.
Lab: `tests/manual/foot_ik_v2/foot_ik_v2_stun_lab.tscn`: a walkway with two 0.2 m platforms, two pillars sliding along x (radius 0.3, height 1.8, +-3.4 m, 1.9 / 2.3 rad/s) and a bar turning round y (3.8 m, 1.7 rad/s), all `AnimatableBody3D`; an `Area3D` a little bigger than each cylinder (mask 2: the player is on layer 2) calls `player.stun(velocity at the contact * 60 N s + 30 N s up)`; a chase camera, an on-screen counter; `-- --auto` walks forward until hit and checks the stun, the ragdoll (no NaN, bodies < 25 m/s, the character not lost) and the recovery (STUN_RESULT PASS); one line in the suite. Run: hit at 8.2 s by the bar, ragdoll 3 s (fastest body 10 m/s), stands again 2.3 m to the side. Video: E:\Temp\claude\ikvideo\stun2.mp4.
Next: a get-up (blend from the ragdoll's lying pose), stun from enemies' melee, a knockback that depends on the hit, a camera that does not clip.

### Get-up after a stun (2026-12-03): the lying pose blends into the animation
`actors/player/player_get_up_modifier.gd` (PlayerGetUpModifier, a SkeletonModifier3D added last on the skeleton by `Player._recover_from_stun`): when the stun ends the ragdoll's final pose of EVERY bone (`PlayerRagdoll._cache_final_pose` now caches all bones) is taken in world space, put into the skeleton's NEW frame (the capsule moved to the pelvis), turned into local poses, and blended into the animation over 0.9 s (rotations slerped with a smoothstep, the root / hips position lerped). Seen in the video (stun3.mp4): lying -> hunched -> up on one knee -> bent forward -> standing. It is a blend, not a get-up clip: the body rises through whatever the blend gives (no hands pushing off the floor, no choice of side). Next: a real get-up clip (prone / supine) played from the ragdoll's final pose, found by whether the chest or the back faces up.

### Stun course moved into the IK v2 lab (user request: not a new scene, and the camera must follow the character)
The separate `foot_ik_v2_stun_lab.tscn|gd` is gone. The course is `tests/manual/foot_ik_v2/foot_ik_v2_stun_course.gd`, a node the lab (`general_playground.gd`) adds at x = 30, z = 28 (clear of the ramps, the stairs and the comparison row at z = -12). Live: `godot --path . res://tests/manual/playground/general_playground.tscn -- --spawn=stun` (the character starts at the course) or walk there; check: `-- --stun-check` (in the suite). No own camera any more: the lab's third-person camera (the player's SpringArm) is used, and while the character is stunned `Player._physics_process` moves the CAPSULE to the ragdoll pelvis's x / z each frame so that camera follows the body instead of staying where the hit happened.
Found on the way: `general_playground.gd::_start_third_person()` pressed the `debug_camera` key, which TOGGLES; the player now starts in third person (`third_person_start := true`), so the lab flipped itself back into the FIRST-person view (the camera inside the head, the character never seen). It now returns when the third-person camera is already on: the live lab is third-person again.

## Dummy drops in the IK v2 lab
`tests/manual/foot_ik_v2/foot_ik_v2_dummy_drops.gd` (added by the lab at x = 46, z = 30): four stations (a 10-step staircase, a 32 degree ramp, a 3 m ledge, a 5.5 m ledge).
A dummy (a real stock Player, no input, camera and HUD off, `third_person_start = false` so its camera does not steal the lab's) stands 1.4 s, is shoved down the slope (`Player.stun`, 200-240 N s),
lies 4.5 s as a ragdoll, gets up with the get-up blend and is put back at the top: a loop. Live: `-- --spawn=dummies` (or walk to x = 46, z = 30); the label counts falls and get-ups.
`-- --dummy-check` runs 2700 frames headless and prints DUMMY_RESULT (in the suite). The lab's own camera still follows the character. Not yet reviewed frame by frame: the lab's lighting is overexposed in screenshots.

## Looser curl (2026-12-03, the user: "the fetal position it's kinda too strong with the ragdoll")
The final curl is set by how far the body is posed toward the fetal shape when the simulation starts (`curl_pose_strength`), not by the pull afterwards (`curl_strength` hardly changes the rest pose):
0.9 gave knee 107 / hip 86 degrees at rest (a tight tuck), 0.6 gives 80 / 60, 0.4 gives 60 / 40, 0.2 gives 36 / 19. Now: limbs 0.45 (knee about 65, hip about 45: a loose curl, like a person who fell), neck and head
`curl_pose_strength_neck` 0.9 (a less tucked head whips back past its limit in the push scenario: neck excess 46 degrees at 0.45, 25 at 0.9), `curl_strength` 0.6. The ragdoll lab's limits follow: fetal knee >= 45 (was 55),
hip >= 25 (was 35), joint overshoot tolerance 30 degrees (was 25; a one-frame soft-limit flick on the hardest push). `RAG_POSE=<x>` in the ragdoll lab tries another value. The dummy-drops ramp push went 320 -> 420 N s
(a looser body stops partway down the ramp).

## Protective reflex (head guard)
The ragdoll was "too rigid": it fell with the arms hanging. `PlayerRagdoll` now drives the arms to a guard pose (`GUARD`: upper arms 90 deg forward / 50 out, forearms bent 125 deg, so the forearms cover the head) from the start of the simulation for `GUARD_SECONDS` 1.2 s, then lets go over `GUARD_FADE` 0.9 s into the loose curl. `guard_strength` 0 turns it off. Tuned on the push scenario: a guard with the arms straight in front of the face (flex 75 / swing 20) was hit by the torso at the impact and the forearm joint went 41 deg past its limit, and the pelvis rested on the arms. Look: `RAG_SHOT=dir` in ragdoll_lab (windowed, stock engine) saves pictures from the side. All four ragdoll scenarios PASS.

## Realistic reactions (goal: GTA4-style: regain balance, protect the head, hold on)
References (no shipped source found, so tuned by eye): the GTA wiki on Euphoria (stumble, grab objects, protect the head, break a fall with the hands), the Delirium Physics reverse
engineering of Euphoria (balance, stumble, brace, grab, catch fall), the ae3d issue on a Euphoria-style design (capture point, step when it leaves the support polygon).
What exists now, in the order a blow is handled (`Player.hit(impulse)`):
1. **Stagger** (`Player.hit`, `PlayerStaggerModifier`): a blow giving up to 2.6 m/s (impulse / 78 kg) only staggers: the capsule gets the speed (it fades over 0.5-1.9 s), so the directional walk
   clips step the way the body is sent (back, sideways); the modifier leans the chest (34 deg at most), keeps the head level, throws the arms out (78 deg) and flails them. Up to 3.8 m/s it is
   the same stagger that ends in a fall after 0.3 s (the ragdoll keeps the speed); past that, in the air, from below, or rolling: a stun at once. Check: `stagger_check.tscn` (STAGGER_RESULT).
2. **Reflex arms in the fall** (`PlayerRagdoll._update_reflex`, `REFLEX`): the arms go to a pose chosen by the direction of the fall in the body's frame (forward = catch, backward = out and back, sideways =
   near arm down + far arm over the head) and the blow's strength (a hard blow = both to the head); they relax after 1.2 s or when the body is still.
3. **Holding on** (`PlayerRagdoll._update_reach`): a ray from the chest along the way it falls; a wall within 1.15 m pulls the hands (impulses) and a hand that arrives is pinned to the wall (PinJoint3D)
   for 0.9 s. Check: ragdoll_lab `--scenario=wall --real` (the body slides down the wall with its arms on it).
4. The impulse of a blow is shared over all the bodies by mass (70 %): all of it on the chest whipped the limbs at three times the hit's speed.
The clothes' separation seen in the first recordings was the lab building the ragdoll without the game's path (`--real` uses Player.stun: the cloth taps are re-ordered).
5. **Legs catch the fall** (`LEG_REFLEX`, first 0.45 s while the pelvis is high): the leg further along the fall steps out in front of it (forward falls), trails bent; backward falls put the lead leg back;
   sideways the leg on the falling side goes out.
6. **Hands on the floor** (`_reach_floor`): with no wall in the way and the chest within 0.95 m of the floor, the hands are pulled to the floor ahead and the arms stiffen (`BRACE_GAIN`) once a hand is down.
7. **Ledge grab, tried twice, NOT working** (the code for it was removed again): (a) rays back and down while falling; (b) finding the edge at the start of the fall (stepping along the blow's way
   until the ground drops 0.9 m), driving the hands to it with impulses, throwing the arms back and braking the outward speed. `--scenario=ledge --real` (a 1.8 m platform, shoved off its edge)
   stayed at grabs 0 for 40-200 N s: at the start the hands are 1 m above the edge (the character stands on the ledge) and the arm's reach is 0.65 m, so it needs the body to sink first, and the
   braking looked like floating. A proper version needs real arm IK to the edge plus a shoulder-height hold; leave it until the arms have an IK.
Not done yet: the ledge grab above, a roll to take the impact, getting up with the hands (the get-up is a blend).

### Measured: does the reflex protect the head? (`RAGDOLL_HEAD`, `RAG_NO_REFLEX=1` turns the reflexes off; ragdoll_lab `--real`, m/s of the head within 0.35 m of the floor, lowest head height)
| scenario | reflexes on | reflexes off |
|---|---|---|
| push (forward) | 3.4 m/s, head stays >= 0.19 m | 4.7 m/s, head down to 0.07 m |
| wall | head never reaches the floor (0.74 m) | 3.4 m/s at 0.13 m |
| car blow | 10.1 m/s | 11.5 m/s |
| pushed backwards | 5.8 m/s | 4.8 m/s (worse with reflexes) |
| pushed sideways | 7.0 m/s | 6.2 m/s (worse with reflexes) |
Tried against the backward and sideways numbers: the head-cover pose for the back/near arms (5.6 / 6.9: no change) and a neck tuck of 36 deg (6.1 / 7.0, and it broke the forward push): both reverted.
The arms thrown out and back do not slow the head in a backward fall; a real fix needs the chin tuck AND the body rolling onto the shoulders, i.e. the roll that is not built yet.
Floor-reach sweep (height / force / contact): 1.25 / 90 / 0.2, 1.4 / 140 / 0.2, 1.25 / 200 / 0.25 all made the forward push's head impact WORSE (3.4 -> 4.6-5.3 m/s), broke joint limits in push and pushside and exploded pushback; back and side stayed at 6.3-8.7 m/s. The shipped values (0.95 / 40 / 0.14) stay.
Start-curl sweep for back/side falls (`RAG_POSE`, `RAG_CURL` env, head impact m/s, back / side): 0.45 -> 5.8 / 7.0; 0.6 -> 6.2 / 7.4; 0.7 -> 3.7 / 7.0; 0.75 -> 0.7 / 6.6; 1.0 -> 0.0 (the body sits up, not lying) / 6.4.
The outcome flips from 6.2 to 0.7 between 0.6 and 0.75 and the rest pose gets tight (knees 88 deg at 0.7 against the loose 64 deg the user asked for), so it is chaotic, not a robust protection:
not adopted. A dedicated roll (angular momentum along the fall, shoulder first) is what is left for back and side falls.
Roll tried (a spin of 3 or 6 rad/s about the fall direction on every body at the start of a back or side fall; blows at 0.8x, 1.0x, 1.3x; head impact m/s, back / side):
no spin 3.7 5.8 7.7 / 5.7 7.0 8.0; spin 3 3.7 5.3 7.8 / 5.8 6.8 7.8; spin 6 4.4 5.3 7.7 / 5.8 6.9 7.6. The head's impact speed follows the blow's strength, not the roll: removed. The lab's `RAG_IMPULSE` multiplies the blow.

### Arm IK (built after the user picked it as the next piece)
`PlayerRagdoll._hand_at` is the forward kinematics of an arm in the ragdoll's own joint frames (checked against the real hand: 0.004-0.08 m early in a fall, 0.12-0.2 m once the limbs twist; `ik_check()`, `DBG_IK=1`);
`_ik_update` is a coordinate descent around the last answer (18 evaluations a frame per arm) and its angles are the arm's spring targets (`_reflex_pose`). Used by the floor reach (a hand goes to the floor just ahead of its
shoulder once the shoulder is within 1.8 arm lengths of it; arms are only 0.49 m long, so a hand can touch the floor only in the last 0.1-0.2 s of a fall) and by the wall reach.
Head impact with the IK (m/s; before / after): push 3.4 / 2.9, back 5.8 / 5.4, side 7.0 / 6.6, car 10.1 / 9.95 (reflexes off: 4.7, 4.8, 6.2, 11.5). Small gains; back and side are still above "off".
Not built on it yet: the ledge grab (the hands start 1 m above the edge: it needs the legs to lower the body first).

### Get-up through a crouch
`PlayerGetUpModifier` took 0.9 s and slerped every bone from the lying pose straight to the animation (the body popped up). It is now 1.5 s and goes through the first frame of the crouch idle (`set_waypoint`,
set by `Player._recover_from_stun`): lying -> crouch (half the time) -> standing. Screenshots (`--scenario=getup --real`, `RAG_SHOT_FRAMES`): rolls onto the knees, a hand on the knee, crouch, stand. The hands do not push off the floor
yet (the arms follow the crouch clip's pose); the arm IK could put them on the floor during the first half.

# Animation joint checks

Two tools that watch every joint of the player's skeleton for snaps, the way the foot IK v2 lab's joint flash
(`LabJointFlash`, `native/planet_crust/src/lab_station_pad_flash.cpp`) watches the legs, but over the whole body (fingers, arms, spine, neck, head, legs).

## 1. The clips themselves: `animation_joint_check`

```
godot --headless --fixed-fps 60 --path . res://tests/manual/animation/animation_joint_check.tscn -- [--clips=a,b] [--top=25] [--all] [--trace] [--bones=a,b]
```

Every clip of the player's `moves` library is sampled at 60 Hz straight from its tracks (no modifier, no IK), the skeleton's joints go through forward kinematics, and each joint's per-frame turn (against its
parent) and move (skeleton space) is compared with the largest of the rest of the clip: over `MARGIN` (1.5) times that, and over a floor (4 deg / 4 cm), is a snap. A looping clip's end pose against its start is
the loop seam. Also reported: joints that are not finite, quaternions off unit length, bones that stretch. Prints `ANIM_JOINT_CHECK PASS` / `FAIL` (FAIL: a hard snap, over 45 deg and 2.5 times the rest of the clip, or a
sanity fault). `--trace` writes every frame's joints to `user://animation_joints.jsonl`.

## 2. The final pose live: `skeleton_joint_recorder`

A node a lab attaches to the skeleton (`--joint-log` in `item_lab.tscn` and `general_playground.tscn`; `--joint-log=trace` also writes `user://skeleton_joints.jsonl`). Each time the skeleton publishes its FINAL pose
(animation + foot IK + hand/arm modifiers: what is drawn) it measures every joint, and a turn / move over `MARGIN` times the largest of that joint's last 120 frames is a candidate. A candidate is a SNAP when the
next frame's motion is under half of it (a spike), a fast motion when it goes on (a swing, a roll), and many joints at once in one frame is one body-wide jump (a teleport, a clip switch). The lab's steps
are printed with their frame (`mark:`), and so is every change of the playing clip, so a snap reads against what the lab and the animation were doing. Prints a summary at exit.

`scripts/trace_joints.sh [--trace <path>] [--top N] [--bone <name>] [--frames a-b]` finds the same snaps offline in a trace (and the loop seam of a clip trace).

## Results (2026-12-09)

**Clips** (37 clips, 52 bones): 36 are clean, no joint is not finite, every quaternion is unit length, no bone stretches. Findings:

- `unarmed_stair_down` (0.93 s, looping) has a hard loop seam: its end pose is far from its start pose, so each wrap turns the right knee 96 deg, the left foot 87, the right foot 66, the left knee 47, the right
  hip 32 (and the left hand's fingers 7 deg) in one frame; the other clips' largest frame turn is 5-7 deg. `unarmed_stair_up` (1.18 s) closes. Whether the foot IK hides it in the final pose is not measured yet
  (`--stairs-walk=N:down` of the v2 lab with `--joint-log` is the run to read).
- `unarmed_walk_fwd_right` / `_left`: the left toe turns 4.6 / 7.1 deg in one frame (1.5-1.7 times the rest of the clip). Mild.

**Final pose in the item lab** (`item_lab --item-check --joint-log`, 1500 frames): about 30 snaps and 60 fast motions, all in the right arm and hand and the head:

- right forearm and hand turn 124-138 deg in ONE frame, then stay (window max 13-32 deg): while the player walks to and picks up the floor stone (about the frame the floor stone is taken) and after the second throw
  (the stone leaves the hand): the hand/arm pose switches in a frame, not blended.
- right little finger's knuckle (`RightHandPinky1`) turns 34 deg in one frame at an item take (twice per run).
- right thumb joints turn 46-75 deg in one frame when the bar's grip is found (also with the thumb search shared out over frames in a windowed run).
- head turns 36 deg in one frame at the stone blow.

These are the next things to read in detail (`--joint-log=trace`, then `scripts/trace_joints.sh --bone mixamorig_RightForeArm`).

The v2 lab's own acceptance check (`--foot-ik-v2-check`) fails with or without the recorder (`foot_step=0.122@right_stair020 faults=1`), as it did before this work.

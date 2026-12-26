# Procedural movement lab

`tests/manual/procedural_moves/procedural_moves_lab.tscn`. Press Play Scene: he shows every movement in turn, then you can lead him yourself.
No clip is played: each pose is made from the figures below and the sliders. The real player does not use any of it yet.

## What he does

Stands and shifts his weight, walks, turns on the spot, jogs, sprints, steps back and aside, crouches and goes crouched, jumps, jumps from a run,
takes stairs up and down, jumps to an edge, hangs, moves along it, climbs up to stand, lowers himself over it, steps off a block and lands, stops
at a wall, and changes from one into another before the first is done.

| Key | |
|---|---|
| W A S D | go; 1 2 3 set the pace, Shift sprints |
| Space | jump, or climb from an edge |
| C | crouch |
| Z | keep looking ahead: steps back and aside |
| X | let go of an edge, or lower himself over it (his back to it) |
| P, drag, wheel | pause, look round, nearer or further |

## How it is made (`native/planet_crust/src/`)

- `lab_move_pose_native`: a pose as a row of figures, the rig that puts it on the skeleton, and the blend that carries speed from one movement into the next.
- `lab_move_gait_native`: everything on the feet. One table (`ROWS`) gives the cadence, stance, lean, arms and so on for each speed. A foot lands where the
  body will be half way through its next stand; short first steps, stopping and turning come from that alone.
- `lab_move_modifier_native`: the states (on feet, gathers, leaps, in the air, hangs, climbs, lowers).
- Stopping from a run (`brakes`, `ran` in `step_feet`): the steps stay quick and get short, land well ahead of him, and the trunk stays back. When the cadence went down with the speed he took
  one long step, the other foot stayed 54 cm behind and pulled the hips down 12 cm: it looked like a knee going down. He rests only once he is really still, or the clock of the arms jumps.
- `lab_move_clear_native`: keeps the arms out of the trunk and the legs, by the outline of the clothed mesh itself. After the pose is made, points of each arm that are inside (or nearly)
  turn its shoulder and elbow until they are out. Behind the ribs an arm may only be out to its own side: by the nearest way, a hand swinging from back to front jumped through him.
  It keeps nothing between frames, so it is never late. A hand that holds an edge is left alone; there the legs go round it (`FIRST_OUT`, `KNEES_OUT`). The human's own
  `ArmClearance` is off in this lab (it knows no chest, and lags).
- Walls, stairs and platforms: the arms are kept out of them by the same turning (`walls`, `in_wall`); the legs and the trunk are not pushed, their path is right: the climb's keys keep him
  0.34 to 0.58 m off the wall, a foot lands where the whole shoe (0.35 m, longer than a tread) is clear of the next step and may stick out over the free side (`foothold`), and
  `off_walls` keeps a foot from a wall by the way it points. A hand that grabs goes up before the wall with its fingers up, then over the edge and down on it (`grab_hand_up`).
- At an edge (`climb_pose`) there are two hangs, after photographs of people who do it. With a wall under the edge (`wall_under`) he braces: hips 0.56 m out, arms long, the balls of his feet on the
  wall one over the other, and he climbs by steps on it (`WALL_STEPS`, `BRACE_*`), so that a foot always pushes until the other is nearly on top. With no wall there he hangs free by his hands
  (`BODY_*`, `SECOND_*`). Both go over the edge the same way. A platform he can pass under does not bar his way (`OVERHEAD`).
- Over the edge he always has at least two of his hands and feet on it (`alone` in the check). The first foot goes over and is put down flat, and he rests on it. Then the hand beside that leg goes from the
  edge to a place on the top, his weight goes over the first foot, the other hand follows (`HAND_GOES`), and only then the second leg folds behind him and steps in beside the first, the first hand stepping on ahead (`HAND_NEXT`). With both feet on
  the top the hands let go and he stands up from a squat.
- From 1.35 to 3.9 s that way over is not made by hand: `tools/climb_path/solve_climb_path.py` finds it (both legs, both arms, their thickness, the corner, reach, and what the joints of a person allow:
  [human_joint_limits.md](human_joint_limits.md)), `put_climb_path.py` writes the tables. Change what the solver asks for, not one table: they only fit together. A foot that seems to need the legs wide
  apart means the hips are too low or the pelvis too tipped.
- The planted hands pull the body to them (`hold_on`): hips asked for higher than the arms reach are dragged down again, and the legs fold too far. `shoulder_at` must follow the bent back exactly for that.
- No two climbs are the same: `vary(take, channel)` gives each hang (`settle_in`) and each climb (`set_out`) its own numbers from `seed`: which leg goes first (the right one mostly), how fast each part
  goes (`PARTS`, `PART_RATES`, `PART_VARIES`; the rest on the foot differs most), where the feet are put, how he leans, looks and lets go. While he hangs a foot now and then takes another place
  (`shift_feet`). The "Every step different" slider (`variety`) scales all of it; at 0 every climb is the same. The lab takes another seed each time it starts, the check seed 1.
- `lab_moves_native`: the stage, camera, panel, shows and the check.

Things that were hard to find:

- Fit the hips before the feet: a foot held within reach of hips that have not come down yet pops as it leaves the ground.
- An ankle at the height of its hip turns the leg over. A lifted foot stays 0.15 m under the hip.
- In a run the foot in the air is placed by thigh and knee angles (`JOG_THIGH`, `JOG_KNEE`, `SPRINT_*`), not by a path over the ground: as one foot lands, the other must still be
  far behind with its heel at knee height, or he looks robotic. Fitted to side photographs and to the Kimodo `athletic` jogs. The first and last angles must match how the leg really leaves and lands.
- Hips low and a bent knee at push-off look like sitting: the knee opens to about 35 degrees there, and the foot lands close under him (`back`).
- Where a foot leaves the ground is taken at the moment within the frame; a whole frame is 10 cm at a sprint and snaps the leg straight.
- A state hands over in the same frame as it ends, or one frame stands still and reads as a jerk.
- He can lose his speed between asking for a running jump and the take-off: it is a hop then.

- A hand that held nothing has no place to blend from: blended from an old one it was a metre off as he grabbed an edge. And what is left of a blend pulls the body down after the hands are set, so
  `hold_on` works on the pose that is shown.
- A wall slows him without his own push: the legs must be told (`Body::gains`), or he does not step as one who brakes.

## Checks

```
godot --headless --fixed-fps 60 --path . res://tests/manual/procedural_moves/procedural_moves_lab.tscn -- --moves-check
```

`--only --show=NAME` for one, `--seed=N` (1 to 39) for other climbs (after a change to the climb, run `edge` and `free` with 1 to 16), `--trace` for each frame, `--lowest` / `--highest` with every slider at that end. It measures every frame of every show:
the angles of the hips and knees against what a person can do ([human_joint_limits.md](human_joint_limits.md)), sliding feet, reach, sudden knee and joint changes, shoes in the ground, hands off the edge, and that he ends standing.

It also measures how deep the mesh of an arm goes into the trunk or a leg (`clip`, at most 10 mm; the upper arm may press 30 mm into the shirt). `--no-clear` shows it as it was with
`ArmClearance`, `--loosest` puts only the "Loose arms" slider (how much one swing differs from the next, 0 to 2) at its end. An arm against the other arm is not measured. With `--loosest` a hand still goes
26 mm into the chest for a moment in `mix` (a fast crouched turn).

`walled` is how deep any point of the whole clothed mesh is in a block of the stage (at most 10 mm; 5 mm is the most at the usual settings, a finger for a few frames as he grabs the edge).
`off_wall` is how far a shoe that should press on the wall is from it (at most 15 mm; 2 mm now).

At the usual settings all pass. Known and left: with **every** slider at its highest at once the fastest runs and landings jerk more than the
limits, hands go into the body in them, and a foot goes 24 mm into a wall that stops him; with every slider at its lowest, two shows end before he has finished turning or stopping.

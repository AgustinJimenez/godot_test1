# 115 - Procedural movement lab

**Paused by the user on 2026-12-26.** Nothing is broken or half done; committed and pushed on the same day.

Goal (user): more made movements around the procedural walk (task 110): turn in place, jog, sprint, running jump, crouch, crouched walk, hang from an edge, edge to standing, stairs and what else is
missing. Realistic, athletic, not robotic, not symmetric, never the same twice, no shaking, no clipping, all of it from parameters. In the lab first; the real player is not touched.

How it works: `docs/procedural_moves.md`. What the joints of a person allow, with sources: `docs/human_joint_limits.md`. This file is only the state.

## Done

- [x] Turning in the walk lab (`docs/procedural_walk_experiment.md`).
- [x] The lab, `tests/manual/procedural_moves/procedural_moves_lab.tscn`: stand, walk, turn, jog, sprint, sidestep, crouch, jump, running leap, stairs up and down, hang and climb with a wall and without one,
  drop, a mix, wall. Side and behind cameras.
- [x] From the user's remarks, in order:
  - Jog leans forward, more athletic, looser arms that keep clear of body and legs; stops without the knee dipping.
  - No knee or shoe in the wall; he hangs with his feet and body on the wall when there is one.
  - He puts the foot up, rests on it, then pushes; timing and which leg goes first differ every time.
  - Always two hands or feet on the platform.
  - No frog legs over the edge: solved path (`tools/climb_path/`), hip and knee limits in the check.
  - No folded wrist as he gets up: the first hand steps on ahead, wrist limit in the check.

## State of the checks (2026-12-26, double engine)

- `--moves-check` passes for all 16 shows; 32 climbs (seeds 1 to 16, with and without wall) pass, also the climbs with every slider at its lowest and highest. `scripts/check.sh` passes.
- The user has seen the video of the wrists but has not given a verdict on it.

## Open

- [ ] The user's verdict on the last climb, then on the other movements.
- [ ] **Single-precision library not rebuilt** since the jog changes. Build single first, double last.

# Video-model review of the usable HY-Motion clips on the character (2026-12-11)

VideoChat3-4B watched each clip on the Y Bot mannequin (`hy_clip_viewer.tscn`, no wall or ledge in the scene) against its prompt. It is a harsh judge here: most prompts name a ledge or a wall that is not in the video.

| verdict | clips |
|---|---|
| matches (yes) | HY_HardLand |
| partly | HY_WallRun |
| no | FallCatch, HangIdleA, HangLook, HopUpHold, LeapSideRight, PoleUp, PullupTop, RollLand, ShimmyLeft, SlipFall, SlipOneHand, VaultWaist, WallUpA, WallUpB, LadderDown, RopeClimb |
| unclear (the answer was not parsed) | LeapForward, LeapUp, LeapSideLeft, LadderUp, ShimmyRight, SlideFeet, VaultLow, HangIdleTired, WallDown |

Problems it named most: "the body sinks into the floor" (LeapForward, VaultLow, SlideFeet, RollLand), "jitter", "limbs bending unnaturally", and for the leaps "the arms do not stretch out to a ledge".
By eye on the same footage the leaps, the pull-up, the vault, the fall-catch and the slip-fall read as plausible bodies in motion; none of them has a wall to touch, so a verdict of "no" for the wall / ledge ones is partly the missing scene. The body-sinks-into-the-floor remark is worth checking (the retarget lifts the rest pose so the feet stand on y = 0; a clip that crouches or lies low may still put the feet through it).
Treat the `usable` rating as "a plausible base under the game's own IK and physics", not as "finished animation".

## The "sinks into the floor" remark, measured
Lowest foot joint (ankle / toe) height over each usable clip, straight from the motion data: 0.21-0.26 m for every clip but two (the SMPL-X ankle and toe joints sit about 0.2 m above the floor of HY-Motion's own convention, and the game's loader lifts the rest pose to put the feet on y = 0), so no clip sinks. Two float: `HY_SlideFeet` (lowest 0.56 m: the pelvis is higher than a body lying on the ground, about 0.3 m of float) and `HY_RollLand` (0.51 m, a roll: expected). The video model's sinking claim is not supported; the slide's float is real and would need a lower root.

## Second pack's first picks (reel2, 14 clips, same method)
partly: SlideLow. no: HangTired, RopeA, RopeB, RopeC, ShimmyA, WallDownB, WallUpD. Unclear (not parsed): DropHang, HangSwing, LadderDownA, PullupLedge, ShimmyB, WallUpC. (This reel was cut before the upright test: WallDownB lies on its back and ShimmyB flips, both are now unpicked.) The reviewer keeps saying no where the prompt needs a rope, ledge or wall that is not in the scene, so these verdicts say little about the climbing ones; its "partly" for the slide is the best match it gave.

## The lab recordings with the real geometry (2026-12-11, VideoChat3-4B, `review_reel.py`)
These show the walls, pole, zipline and ledges, so the prompts can be judged. Its verdicts, as given:
- **pole:** "takes hold of the pole, climbs up, comes down, goes around the pole, and jumps off. Yes, it matches the intended motion. No visual problems."
- **cover:** "crouches behind the wall, slides sideways along it, and then stands up. It matches. No visual problems."
- **wall run:** "runs along the wall, then jumps off and falls. It matches. No visual problems."
- **vault:** describes a run, a jump and a landing on the far side of each block (no verdict given; the output repeats itself).
- **zipline:** "jumps up, grabs a zipline with both hands, and then lets go ... falls to the ground and stands up"; it also says the legs bend at the wrong angle and the body sinks into the ground (the ride itself is not mentioned: the 6 s cut may be too short, the line is 12 m).
- **slip:** "instead of one hand slipping, both hands slip, and the body swings ... the fall is not smooth ... does not match" (limbs bending, jitter, sinking named).
- **gap leap:** "attempts to climb the wall but repeatedly fails to reach the next ledge, falling back down" with "jitter". The lab check on the same run records every leap caught (12.3 m climbed), so either the 8 s cut reads the catch-and-hang as a failure or the reviewer is wrong; unverified.
Net: pole, cover and wall run are confirmed by a model that could see them; the slip, the zipline and the leap are not, and the gap leap contradicts the lab's own numbers.

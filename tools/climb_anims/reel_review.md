# Video-model review of the usable HY-Motion clips on the character (2026-12-11)

VideoChat3-4B watched each clip on the Y Bot mannequin (`hy_clip_reel.tscn`, no wall or ledge in the scene) against its prompt. It is a harsh judge here: most prompts name a ledge or a wall that is not in the video.

| verdict | clips |
|---|---|
| matches (yes) | HY_HardLand |
| partly | HY_WallRun |
| no | FallCatch, HangIdleA, HangLook, HopUpHold, LeapSideRight, PoleUp, PullupTop, RollLand, ShimmyLeft, SlipFall, SlipOneHand, VaultWaist, WallUpA, WallUpB, LadderDown, RopeClimb |
| unclear (the answer was not parsed) | LeapForward, LeapUp, LeapSideLeft, LadderUp, ShimmyRight, SlideFeet, VaultLow, HangIdleTired, WallDown |

Problems it named most: "the body sinks into the floor" (LeapForward, VaultLow, SlideFeet, RollLand), "jitter", "limbs bending unnaturally", and for the leaps "the arms do not stretch out to a ledge".
By eye on the same footage the leaps, the pull-up, the vault, the fall-catch and the slip-fall read as plausible bodies in motion; none of them has a wall to touch, so a verdict of "no" for the wall / ledge ones is partly the missing scene. The body-sinks-into-the-floor remark is worth checking (the retarget lifts the rest pose so the feet stand on y = 0; a clip that crouches or lies low may still put the feet through it).
Treat the `usable` rating as "a plausible base under the game's own IK and physics", not as "finished animation".

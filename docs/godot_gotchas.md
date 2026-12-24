# Godot and animation gotchas

> Moved from `AGENTS.md` on 2026-12-24, word for word. All GDScript has since been ported to C++ (`native/planet_crust/src`): a `.gd` file named here is now a native class (one of `tests/` is run by the scene of the same name), and "script fallback" no longer exists. Version numbers say where a trap was seen; the project is now on 4.8.

## Godot and animation gotchas

Godot 4.6.2 can segfault if an `AnimationLibrary` attached to a currently crossfading
`AnimationPlayer` is mutated. Stop the player immediately before adding lazy-baked animations.
Character Editor adapters must disable `PlayerBody.autoplay_default_animation` before the body enters
the tree; do not start gameplay idle and then stop/seek/deactivate it from the editor's `_ready()`.

`SkeletonIK3D` is a dead end in Godot 4: it is deprecated ("may be changed or removed") and can
silently do nothing - `is_running()` returns true and `influence` is 1.0 while it applies no
`bones_global_pose_override` at all, so an IK-driven pose never moves and the failure looks like a
frozen limb rather than an error. Do not start new leg/hand IK on it; solve the bones directly
(`Skeleton3D.set_bone_global_pose` + an analytic two-bone solve) or reuse the project's own solver.
When porting a Godot 3 project with `--convert-3to4`, the converter still leaves `intersect_ray(from,
to, [node])`, `get/set_bone_custom_pose`, and a user `var velocity` on a `CharacterBody3D` broken;
`CapsuleShape3D.height` also changes meaning (total height in 4.x vs cylinder-only in 3.x), which
silently sinks a character into the floor.

`SkeletonModifier3D` can evaluate more than once per physics tick, including `delta == 0` refreshes.
Do not skip the whole zero-delta pass: gate only time/history advancement, then reapply cached output
so whichever pass runs last still exposes the final pose. Headless and live call patterns can differ,
so changes in this area require live confirmation.

CSGBox3D collision (and other CSG shapes) is not registered on the very first physics frame after
scene load; a `PhysicsDirectSpaceState3D` raycast or `intersect_point` run at frame 1 silently
finds nothing even where solid geometry exists. A one-off diagnostic script that spawns a
character and immediately probes the physics space will get false "no collision" results -
settle at least ~30 frames first, or reproduce the same settle/hold history the real bug needs
anyway (see the Foot IK ownership rules below on why a cold spawn often doesn't match a live
repro's state either).

`CSGShape3D.use_collision = true` always bakes a concave `ConcavePolygonShape3D` trimesh for
its collider, even for a plain box - never a cheap convex primitive. This is invisible in
script-side timers (Foot IK's own `solve()` cost, `Performance.TIME_PROCESS`) because the extra
cost is inside the physics engine's own collision query; it shows up only as an elevated
`Performance.TIME_PHYSICS_PROCESS` (`physics_ms`), especially when many raycasts/character
controllers repeatedly query the same CSG box (e.g. every foot of every nearby Foot IK
character, every physics frame). If a CSG box exists purely to be a physical platform/ground
contact, give it a sibling `StaticBody3D` + `CollisionShape3D(BoxShape3D)` instead and set
`use_collision = false` on the CSG node - see `FootIKStairSurfaces.finalize_authored_box()` and
[012](../AGENT_TASKS/012_foot_ik_ramp_cross_slope_penetration.md)'s "Preview-scene FPS drop" section
for a full writeup of the symptoms this produces (fps collapsing to single digits specifically
near the affected geometry, fully recovering elsewhere, with CPU-side process/solve timers
staying flat and misleadingly innocent throughout).

`HeightMapShape3D` (Jolt) splits every cell along one fixed diagonal (p10-p01, i.e. top-right to
bottom-left in x/z). A terrain mesh that picks its own diagonal per cell ("ridges stay crisp") disagrees
with it in about half the cells, 10-40 cm on rough ground, so the capsule and Foot IK stand on a surface
that is not the visible one and the feet look like they float or sink even when IK is perfect. Always
split the mesh (and any height lookup that places things) the same way; `world_surface_check.tscn`
guards it. When "IK looks bad on terrain", compare the visible mesh to the collider before touching IK.

Any retry/search loop that runs from `_process`/`_physics_process` needs a cooldown on failure,
not just a success-path exit. `FootIKGroundSampler._request_overheight_split_safe_zone` re-ran
a ~6500-raycast ring search every single physics tick whenever the search failed to find a
valid point, because the only gate was "do we already have a valid cached target" - a
perpetually-failing search never caches anything, so it re-triggers forever with zero backoff.
Symptom was identical in shape to the CSG-collision gotcha above (fps collapsing to single
digits near specific geometry, `process_ms` staying flat and innocent, only `physics_ms`
elevated) but persisted indefinitely instead of a few frames, and only during idle animation
near a support-height difference - see
[014](../AGENT_TASKS/014_foot_ik_preview_scene_fps_collapse.md) for the full trace (a live A/B
- "disabling this system fixes it" / "changing animation state fixes it" - is what actually
found it; a GPU trace had earlier pointed at a real but much smaller, unrelated startup cost
and was wrongly treated as the whole answer). Any future search-with-fallback loop in this
codebase should cache an explicit "don't retry until frame N" cooldown on the failure path,
the same shape as `_landing_grace_time` or this fix's `split_safe_retry_after_frame`.

Procedural bone corrections belong in `SkeletonModifier3D`, not an ordinary node's `_process()`.
Snapshot all base animation poses before changing an ancestor chain. When a paused tuning UI changes
modifier data, call `Skeleton3D.advance(0.0)` to refresh the rendered result.

For animation-derived gaits, compare the **whole** final skeleton against the source across every
frame before replacing a leg chain: matching shoe rotation alone can still put the toe through the
floor or leave both feet floating. Test final skinned shoe vertices, not just foot/toe bone origins.
Build/retarget references on a private skeleton (the retargeter may pose its target). A flat-ground
pelvis clearance offset cannot rescue a stair clip whose phase, root travel, and tread geometry do
not align; measure the unmodified source against the intended terrain first. See
`docs/procedural_walk_experiment.md` for the lab evidence and checks.

`AnimationPlayer.play()` can select a clip before its pose is applied. Gameplay autoplay must publish
that first pose before a zero-delta modifier refresh can cache the imported pose as animation history.
Initial grounded placement must initialize pelvis, targets and legs together; borrowing a loop-seam
release or interpolating from an unrelated imported pose can drag feet through the starting terrain.

Animation loop resets are real discontinuities. Before fixing a periodic seam snap, read
`docs/known_issues/animation_loop_reset_seam.md` and use the existing discontinuity suppression.
Compare final bone quaternions, not Euler angles, which can jump between equivalent decompositions.

Retarget complete deforming chains, including fingers. Never copy raw local deltas or world-space
swings directly between rigs; convert through source and target parent rest frames. The synchronous
implementation is `_humanoid_retarget_local_pose()` in `player_body.gd`. Preserve source loop modes;
only explicit gameplay aliases may force looping. Make controller-driven clips in-place and keep
presentation-only comparison offsets out of gameplay animation data.

Godot actor forward is local `-Z`; horizontal yaw toward a direction uses
`atan2(-direction.x, -direction.z)`. Configure asset-facing offsets on visual children, not on AI,
collision, or navigation parents.

`AnimationNodeStateMachine` has no working `start_node` property in Godot 4.6.2 (assigning it errors
"Invalid assignment" for both `String` and `StringName` - only `states/Start/...` sub-properties
exist, found via property-list introspection). Node-add order does not determine the initial state
either; observed starting on the same state regardless of insertion order. A `Start`→state transition
with `ADVANCE_MODE_AUTO` also had no effect. What actually works: call
`(anim_tree.get("parameters/playback") as AnimationNodeStateMachinePlayback).start(&"StateName")`
explicitly - but only after `AnimationTree` has processed at least one real frame (a physics frame if
using `_physics_process`); calling it synchronously right after building the tree (same call, before
any frame ran) silently does nothing since `parameters/playback` isn't live yet. Defer the forced
start to the first `_physics_process`/`_process` tick instead of doing it at tree-construction time.

**Retargeting a new source skeleton (ALS, other packs): check the bone names the map assumes, then check
a hand.** `HumanoidRetargeter` finds each rig's rest facing from the hips, head and clavicles by name;
`PlayerBody.BONE_MAP` says `Head`, ALS says `head`. A name that is not found gives a facing 180 degrees
wrong, and the arm IK then mirrors the arms (left hand on the right side) while the legs look fine.
After retargeting any clip, print the hands/feet relative to the hips at 4 phases and compare with the
source clip (left hand must keep the sign of its source side, opposite the same-side foot's swing);
`PlayerTempWalk` shows the fix (use `head` for ALS). `match_arm_positions=false` leaves the arms in a
T-pose, so it is not a workaround. Walk playback on the stairs is clamped into one band for every clip, so
clips with different loop lengths stepped at different rates; `stair_cadence_match` (Body node, 0..1)
scales the band by loop length. `scripts/check_foot_ik_v2.sh` has per-direction vibration checks (floor,
stairs up/down/backward/45/sideways) built on `trace_v2.sh --snaps`, whose "IK jerk" column is the
per-frame change of what the IK adds to the animated foot (judge the IK by that, not by raw foot speed:
strafe clips already swing the foot ~14 cm per frame).

**Mixamo (and other root-motion) clips: check the hips travel axis.** `HumanoidRetargeter.make_clip_in_place`
removes the hips' X/Z travel assuming local Y is up, but this rig's hips have Z up and Y forward, so a Mixamo
forward walk kept its travel: the body walked ahead then snapped back at the loop. `PlayerTempWalkNative.in_place`
finds the up axis from the parent's rest basis and removes the other two (and returns the clip's walking
speed in m/s). A forward walk is played at `ground_speed / WALK_REF_SPEED` (1.6), so a clip with shorter steps
looks fast at the game's 3.2 m/s: `PlayerTempWalkNative.PLAYBACK_SCALE` slows it (the user picked 0.575 for the
Mixamo walk, feet slide a little). **The player currently walks with the Action Pack Mixamo `walking.fbx`
(`player_temp_walk.gd` loads it, `PlayerTempWalkNative` holds its speed and rules, not UAL1 `Walk`); headless checks still use the UAL walk on purpose
(`DisplayServer` is headless), so when this becomes permanent, move it into `UAL_GAMEPLAY_CLIPS`/the library
build properly and re-baseline the vibration and comparison limits in `scripts/check_foot_ik_v2.sh`.**
Tried and rated by the user: ALS `Walk_F` (arms need the `head` fix), UAL1 `Walk_Formal`, UAL2
`Walk_Carry` and zombie walk (all fine); the Mixamo walk was the pick.

**A foot must never hover (user rule, after playing Uncharted 4, 2026-10-11).** Uncharted 4's IK only
covers small steps; past that the character slides to a safe zone where both feet have ground (or falls if
pushed). v2 does the same: a resting foot with no ground within reach reports `FootIKV2Modifier.ledge_push()`
(horizontal, away from the void) and `PlayerLedgeNudge.nudge` (called from `player.gd` before the v1-driven
`_nudge_to_ledge_safe_zone`, which it replaces whenever v2 is installed) slides the capsule 1.2 m/s that way
until both feet are planted. Do not "fix" a hovering foot by squatting (the 0.40 m pelvis drop was the older
bug) or by letting the foot keep the animation height. The stairs-edge check now requires float <= 4 cm.

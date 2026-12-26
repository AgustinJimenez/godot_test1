# Procedural walk experiment: findings and next steps

This is the focused record for the independent walk prototype in
[`tests/manual/procedural_walk/procedural_walk_lab.tscn`](../tests/manual/procedural_walk/procedural_walk_lab.tscn).
For the broader Godot animation survey, see
[`PROCEDURAL_ANIMATION_RESEARCH.md`](PROCEDURAL_ANIMATION_RESEARCH.md). For the stair locomotion
decision and gameplay integration context, see
[`AGENT_TASKS/031_stair_locomotion_strategy.md`](../AGENT_TASKS/031_stair_locomotion_strategy.md).

## The body (2026-12-24)

The lab walks with the general playground's character, made by `WalkBody` (`lab_walk_body_native.*`): by hand the saved
parametric human (the profile's, else the first saved one, else the default male). A check takes the default male, the same
on every machine, and the limits are his; `--saved-character` runs it with the saved one. MotusMan, on whom the lab was
first made and the older figures below were measured, is gone from it, and so is `--stock-character`.

Every clip is retargeted to the human: the idle is the player's (`HY_Idle_Default_v2`), the stair clips come from their
FBX. The aim walk was MotusMan's: `assets/animation/aim_walk/aim_walk.scn` keeps the clip with the skeleton it was made
for, and no body. The human's feet start level and side by side under the hips, and its own shoes are measured.

On the stairs (`lab_walk_course_native.cpp`):

- A planned step counts from where the last one was before it was moved along its tread (`Step::free_z`). Counted from the
  moved one, the moves added up to half a metre at the foot of the stairs, and the legs locked.
- Where each foot is at any moment of its cycle is known from the plan. The hips start down, and a swinging shoe starts up,
  before the tread is there. A sprint asks for its hips only while its sole is on the ground.
- A tread keeps clear what the standing shoe really reaches, toe and heel, measured for each body.
- The sprint on flat ground uses the same foot path. Its clip opened a knee 67 degrees between two keys: it is smoothed.
- "Descending Stairs.fbx" was exported with its feet held over a flat floor and ends in a squat.
  `walk_restore_descent` gives the feet their treads back and closes the loop.

`--course-check` takes every gait over the stairs, the stair-down one too, and asks each to be smooth (`--course-only=NAME`
for one). All eleven checks pass.

On flat ground the made walk had its swinging shoe 2 cm over the floor from the first frame to the last, so it hopped at
every lift-off and landing: that clearance now comes and goes with the swing.

## The natural walk (2026-12-24)

The walk that is made looked like a robot: flat feet, stiff arms, a crouch, a shuffle of 0.67 m/s and every step the same.
`WalkStyle` (`lab_walk_style_native.*`) gives it the rest of a walk, all of it by sliders in the panel on the right
(*Natural motion*; off, it is the plain walk again, with its own stride and arm swing):

- **Feet:** they land on the heel, go flat, and leave over the joint of the toes, which stay on the ground. The roll is about
  that joint, not the floor under it: about the floor the shoe slid 3 cm and went 2 cm in.
- **Hips:** they turn, tilt, sway to the foot that stands and surge ahead twice a cycle. Their height is as much as the legs allow
  ("The legs"). The stride is 0.375 m to each side of the middle of a step at 0.82 cycles/s, 1.02 m/s.
- **Speed:** *Walking speed* sets pace, stride, arm swing, hip turn and bob together, as a person does it (6.5 mm of step for each
  step a minute); each can be changed after it.
- **Upper body:** the chest turns against the hips over three bones, the head stays steady, the arms swing with a lag, the elbow
  and the wrist after them, and the hands hang loose.
- **Variation:** the arms' swing, centre, timing and elbows, the steps' length, width, lift and roll, slow drifts of chest and head, and looks aside. The arm, torso and glance ideas are those of the clip viewer's
  `ClipWalkLayer` and `ClipGaitDrift`; here they are a function of the cycles walked and a seed, with no state, so a frame is the
  same however it is reached. *Another variation* takes the next seed.
- **Stairs:** on the way to them the hips and the feet go back to the plain, level ones and the stride to 0.20 m; the upper body
  keeps its style.

`--natural-check` holds it: shoes on the ground and not sliding, no snap, a head steadier than the chest, steps that differ, the
same walk told twice, the knees as a person's at three moments, each slider alone at both ends, and what is changed while it walks
(blend, stride, variation, stairs in mid-step): nothing may jump. `--lab-check` is of the plain walk.

### Not a mirror (2026-12-24)

With every curve the same for both sides half a cycle apart, the walk was a mirror image of itself, whatever changed from step to step.
`WalkStyle::habit` gives each seed a walker with habits, always the same: one arm swings more, hangs further ahead, bends more and is
later; a shoulder hangs, the head tilts, the chest faces a little aside, a foot turns out, a foot lands further ahead, a step is
quicker, a hand is more closed. *Left / right uneven* is the size of all of them (0: a mirror again). The feet also turn a little
differently at each step and the pace drifts (*Vary pace*). The fingers, spread in the idle, come together with *Loose hands*.

`--natural-check` asks for hands that swing
3 cm apart (`sides`), and walks eight other seeds for the shake.

### The shake (2026-12-24)

As a foot landed, its knee went out, in and out again within 15 frames: its speed changed by up to 8 degrees a frame in a single one.
There was no one cause: the foot's pitch had a corner at each key, it changed from rolling over the ball to over the heel at
once in mid-swing, the swing started and ended with a push, the hips were lowest at the wrong moment, and a knee close to
straight makes much of every millimetre. So the pitch is now a cubic B-spline, the swing starts and ends with no push, the pivot
goes from ball to heel over the whole swing, and those curves with the hips' were **fitted together** (least squares, on this body's leg)
to a person's knee curve and to little change of speed, over longer, shorter and uneven steps. Change one alone and the shake can come
back: `--natural-check` prints it as `knee_jolt` (1.4 now, 3 is the limit). `tools/walk_gait_fit/fit_step_curves.py` is the fit.

### The legs (2026-12-24)

A review found that the walk only held at its defaults, and looked seated: 32 degrees in the knee that is left behind.

- **Hip height** was a formula with the stride in it, right for one setting. `styled_height` now goes through a whole cycle of the
  very steps the legs take, both sides, and puts the hips as high as every moment allows, whatever the sliders say. The margin for
  random steps is not fixed: `longer_step` knows the next ones, and the hips come down only for the long ones.
- **The feet land nearer and leave further behind** (*Feet behind the hips*), as a person's do. The knee left behind has 22 degrees
  now. A person's knees are straighter still (about 10 in the late stand): the height is held down by the landing leg and
  the standing leg alike, so only a shorter stride would lift it.
- **The knee takes the weight** (*Knee give at landing*): the hips sink 15 mm, deepest an eighth of a cycle after the foot is
  down, so the knee lands at 23 degrees and gives to 32. Sunk sooner, it was already bent as it landed. `--natural-check` asks for 4.
- **What is changed while it walks** comes in over about a second (`WalkStyle::ease_to`, `settle`), and the planned steps are made
  again (`plan_again`). Before, *Walk blend* left the feet up to 0.8 m from the body for good, and stairs moved the foot
  by 11 cm in a frame.
- **Three older faults** of the plan: every planned step took its height from the first one's foot, whose shoe is 6 mm different;
  a landing over stairs was cut short by the reach from where the hip was as the foot left the ground; and by a rounding the
  hips' look ahead saw the landing in one frame and not in the next.

### Setting off and coming to a stand (2026-12-25)

*Stop* / *Walk* (or S). Before, the walk had one speed and nothing else. `WalkPace` (`lab_walk_pace_native.*`) is the share of the full
speed over the cycles walked, and **a foot lands where the body will be half way through its stand**. At full speed that is the
old place; as he sets off the steps are short, and as he stops the last but one lands where he will stand and the last beside it.

- A change is only taken up with both feet down, so no foot in the air changes its aim. He rests in the double support.
  He can be asked again before he is done.
- **The first foot** is chance (`WalkStyle::first_foot`), a little more often the one this walker likes (*Left / right uneven*). For the other
  foot the cycle goes on by a half as he stands, when nothing of it shows; asked again before the arms are still, he goes on with the next.
- What the walk does (arms, chest, hips, roll, lift) is as large as the feet are apart. The hips come down only for that: with a
  safer figure he crouched before his first step.
- A short step into a quick walk arrives as late as a whole one, or the foot waits too far ahead of the body and the knee locks.
- His weight goes over the foot that stays, he leans into it, and he breathes as he stands. Sliders: *Steps to set off*, *Steps to
  stop*, *Weight shift first*, *Lean to start / stop*, *Breathing as he stands*.

`--natural-check` asks him to stop at eight moments of a cycle, to set off again, and to change his mind on the way (`NATURAL_WALK_STOP`).
Not on stairs (the course sends him on), not in the plain walk or the clips. The idle he stands in is one still pose.

### Turning (2026-12-25)

*Turn left* / *Turn right* (or A / D), as he walks or as he stands; asked again before he is done, it adds up. `WalkPace` has a heading over
the cycles walked beside the speed, the body goes along the path of both, and a foot lands where the body will be half way through its
stand **and points the way the body will**. The outside foot so steps further than the inside one, with no rule for it.

- The head turns the moment he is asked, the chest takes a third of it, and the hips follow with the steps (up to 50 degrees away).
- A foot on the ground keeps its place and its way as the body turns over it. In the air it goes round the turn: straight across, it
  went through the other foot.
- From a stand the foot on the side of the turn goes first. A sharp turn takes from his speed, and he leans into it.
- Told otherwise half way, he is not where a foot was put down for: `turn_reach` lets the hips down as far as that leg needs.
- Until he is first told to turn, everything is as it was, to the number. The stairs are only laid along the way he begins.
- Sliders: *Turn*, *Turn in each step*, *Slower in a turn*, *Head leads the turn*, *Lean into a turn*.

`--natural-check` turns him at six moments of a cycle, walking and on the spot, with a change of mind, a stop and a start on the way
(`NATURAL_WALK_TURN`): no slide or twist of a foot on the ground, no crossing, and he ends the way he was asked to go.

## What exists now

The scene runs the human with a separate `SkeletonModifier3D`. Its **Original** mode generates a
leg gait plus small pelvis, spine, and arm motions from a frozen relaxed-idle pose. Six new
reference-derived modes—UAL walk, aim-walk, UAL sprint, UAL crouch-walk, Mixamo stair-up,
and Mixamo stair-down—sample the repository's existing clips on the human's rig. All four flat
reference modes copy all source bone poses and apply a small whole-body vertical floor-clearance
shift. In moving mode, an analytic two-bone solve keeps their planted feet on accepted world-space
targets while retaining the source upper body and shoe roll. The two stair modes still apply an
independent leg/plant solve because their
clips do not align with this scene's stairs. This is a **hybrid animation prototype**, not
fully generated whole-body motion or a new editable gait profile. A separate optional character
plays the raw source clip beside it for comparison. The UAL clips are retargeted onto a private
sampler rig; retargeting against the live lab skeleton had silently changed its frozen base pose.

The lab does **not** spawn `Player`, use gameplay Foot IK, or alter the other agent's stair work.
Its scripted moving path and visible staircase are visual test geometry, not a physics controller.
Flat moving modes continue indefinitely; stair traversal restarts when it reaches the end of its
finite geometry. Flat reference gaits derive forward speed from source foot travel and clip cadence;
Sprint uses touchdown-to-toe-off ankle displacement so the root stays within leg reach. Sprint
therefore moves much faster than walk; the Original gait keeps its explicit world-space foot lock,
while stair modes
keep their terrain-matched scripted path. These are measured in-place-clip estimates, not authored
root-motion data or a guarantee of zero shoe slide.

The camera starts beside the character and can still orbit freely. The controls are: mouse drag to
orbit, wheel to zoom, Space to pause, Left/Right to step frames,
and a 120-frame timeline to scrub two in-place cycles. Interactive launch now starts with the
**Original** gait moving forward; uncheck **Move forward + lock planted feet** for in-place playback.
Switching flat gaits keeps moving mode on and restarts the path. Reset walk also restarts it. The
control panel reserves space for changing joint/readout numbers so its size does not jump during
playback. Flat reference modes show their plan/contact lock in the moving control. The camera
follows the moving character while an 80 m floor and one-meter grid
recenter in whole-meter increments; the world-space grid pattern remains visually continuous.
Moving mode can pause and step forward, but cannot scrub
backward because foot-plant history is stateful; switch back to in-place mode for arbitrary frame
scrubbing. The gait selector activates one source at a time; selecting stair-up/down automatically
starts a real-height stair traversal (four 0.18 m risers, 0.35 m tread depth). A checkbox reveals
the source actor for an A/B view. Colored hip/knee/ankle/toe markers, knee angles, the worst
per-frame joint rotation and the largest current source-pose difference are shown in the panel.
The step-plan overlay shows six persistent placements (the next three for each foot). These are the
same targets consumed by the moving procedural gait: landing removes one entry and appends one new
entry, while the other five remain fixed. It is therefore usable as planning data rather than a
rolling visualization that subtly revises already accepted placements.
Moving Walk, Aim Walk, Sprint, and Crouch also fill the plan from their sampled source animation:
each foot's forward-most ankle phase defines touchdown, and the clip's measured travel predicts the
world-space contact. Those modes consume entries when their source foot reaches that phase and blend
their legs toward the accepted world target during stance. Sprint releases its feet for the clip's
airborne interval. Live review must still check whether contact transitions look natural.
Step rate, foot travel, lift, blend, and arm swing have temporary sliders. Their settings are not
saved. **Reset parameters** restores all six slider values, including Contact IK, without restarting
the walk; the pace returns to the selected clip's native cadence (0.82 for Original, 1.0 for the plain walk). The first
240 physics frames after each mode selection are also written to bounded
`user://procedural_walk_metrics_<mode>.jsonl` logs. Every record includes per-joint pose error,
procedural/source rotation step, knee flex, ankle target error, root position, and gait phase.

The plain walk's parameters are approximately:

| Parameter | Value | Meaning |
| --- | ---: | --- |
| Step rate | 1 cycle/s | Two complete cycles in the 120-frame timeline at 60 fps |
| Foot travel | ±0.20 m | Front/back target relative to the body; moving stance uses a fixed world target |
| Maximum foot lift | 0.13 m | Swing-foot vertical arc |
| Swing fraction | 40% | Remaining 60% is the support/stance phase |
| Pelvis drop | 0.04 m | Keeps knees flexed at contact |
| Arm swing | 0.22 rad | Small opposing arm motion |

If we create many procedural gaits, these parameters and curves should become separate, editable
Godot `Resource` profiles (for example walk, sprint, crouch-walk), read by one shared gait system.
That profile system does **not** exist yet. Exact replay of a real animation remains an `Animation`
resource; extracting its foot/pelvis/arm trajectories into reusable gait curves would be a separate
tool. The six new modes currently depend directly on the sampled reference poses, especially for
upper-body motion.

## What the iterations taught us

1. **Direction depends on the source rig.** MotusMan's native forward is `+Z`; the scene rotates
   its visual root by 180 degrees, making its world forward `-Z`. The first foot trajectory ran
   backward until the swing travel was reversed. The lab check now verifies frontward travel.
2. **A knee can flip even when the ankle target is continuous.** The first solver projected the
   nearly straight idle knee onto the hip-to-ankle line to choose a bend direction. That projection
   crossed zero during the cycle, flipping the knee plane. The repeatable one-frame jump was about
   48–52 degrees. A stable anatomical forward bend direction removed it; the subsequent maximum
   was about 8.4 degrees/frame.
3. **Reach and landing timing are coupled.** The long initial stride and high pelvis drove the
   landing leg almost straight before the foot settled. A shorter default stride, a small pelvis
   drop, a swing arc with zero vertical speed at the endpoints, and a reachable ankle target brought
   the measured maximum down to about 3.3 degrees/frame. Reducing the jump alone was not enough:
   visually, the foot still seemed to arrive after the knee had extended.
4. **Contact needs its own phase, not just a sine wave.** The current gait reaches the front plant
   earlier (frame 24 for the left foot, frame 54 for the right), then holds the toe at the same
   vertical level during stance while the foot moves backward relative to the in-place body.
   At those frames the measured knee flex is about 27.8 degrees left and 21.6 degrees right;
   the largest joint rotation is about 4.3 degrees/frame and the largest knee-flex change about
   6.5 degrees/frame. Before touchdown the toe is measurably above its planted level.
5. **A flat local stance height is not a foot plant.** In moving mode, each foot captures a
   world-space ankle position at touchdown and retains it through stance. The next swing starts
   from that exact world point and aims ahead of the predicted root at the next touchdown. At the
   default settings, a three-second headless walk traveled 2.00 m, took 144 planted-foot samples,
   and measured zero ankle-to-plant drift at its printed precision; the worst joint change was
   4.58 degrees/frame. This shows the planted **ankle target** is stable, not that the rendered
   shoe is visually perfect or free of floor penetration.

Run the bounded headless check with:

```sh
godot --headless --path . res://tests/manual/procedural_walk/procedural_walk_lab.tscn -- --lab-check
godot --headless --path . res://tests/manual/procedural_walk/procedural_walk_lab.tscn -- --moving-check
godot --headless --path . res://tests/manual/procedural_walk/procedural_walk_lab.tscn -- --reference-check
godot --headless --path . res://tests/manual/procedural_walk/procedural_walk_lab.tscn -- --profile-check
godot --headless --path . res://tests/manual/procedural_walk/procedural_walk_lab.tscn -- --stair-check
godot --headless --path . res://tests/manual/procedural_walk/procedural_walk_lab.tscn -- --toe-check
godot --headless --path . res://tests/manual/procedural_walk/procedural_walk_lab.tscn -- --pose-match-check
godot --headless --path . res://tests/manual/procedural_walk/procedural_walk_lab.tscn -- --flat-mesh-check
godot --headless --path . res://tests/manual/procedural_walk/procedural_walk_lab.tscn -- --infinite-check
```

The in-place check covers direction, joint movement, the complete cycle including its seam, knee
bend at contact, contact target error, and toe height before/after contact. The moving check covers
forward root travel, planted-ankle world error, and joint continuity. The new checks verify all six
references have distinct arm motion, all six hybrid modes stay below 20 degrees of rotation per
frame across a full loop, and both stair paths traverse 0.72 m with planted ankles remaining on
target. The imported stair-down clip itself has a ~63-degree single-frame leg jump at mid-cycle;
smoothing the derived leg/shoe reference over nearby samples reduces the hybrid output's worst
frame from 43.4 to 14.4 degrees without altering the raw comparison actor. Upper-body pose
difference against the reference is under 1.1 degrees across the sampled cycles. `--contact-report`
prints a short per-frame toe/ankle/knee trace for diagnosis. `scripts/check.sh` also passes. These are
**headless measurements, not a confirmed visual verdict**. In particular, the reported `ToeBase`
position is a bone origin, not the lowest skinned shoe vertex; it cannot by itself prove that the
rendered sole touches or does not penetrate a tread. The surfaces are visual-only in this lab.
`--infinite-check` advances Original plus all four flat reference gaits beyond 15 cycles, verifies
their travel matches the extracted stride, Sprint is over twice Walk's speed at native cadence,
moving mode survives gait selection, the floor/reference follow, and the panel remains the same size.

For UAL walk, the initial independent leg gait left both shoes >0.09 m above the plane in some
frames, even after its toe penetration was fixed. It was a phase mismatch, not a clearance issue.
All four flat modes preserve their complete source poses in-place; their moving variants alter the
leg chains for world-space contact. `--pose-match-check` compares **all 73 joints on every frame**
of the loop and separately bounds planted-target error, per-frame leg motion, and unchanged non-leg
joints. Only Hips moves vertically for source shoe clearance; the technical Root bone remains at
ground control. `--flat-mesh-check` skins 1209 actual shoe vertices per frame: neither
shoe penetrates the flat plane, walk/aim-walk/crouch have a near-floor sole throughout the loop,
and sprint retains its airborne phases (64–66 contact frames of 120). The raw UAL walk comparison
mesh itself reaches about 0.047 m below the plane. These flat-mode results still need a live
visual verdict, especially at contact acquisition and release.

Stairs require more than this whole-body height correction. `--stair-source-report` finds the raw
stair-up shoe up to 0.313 m inside the current higher tread and the raw stair-down shoe up to
0.418 m above its support. The clip phase, root travel, and step geometry are not aligned. Simply
copying those poses would worsen the stair demo; they need a terrain-matched trajectory/contact
profile before exact-source matching is appropriate.

## Could clips be converted into procedural gaits?

Yes, **semi-automatically**. An offline importer can sample the entire source pose (already done
here), detect and label contact intervals, extract root travel/stride/foot arcs and pelvis/arm
curves, then fit those into editable gait-profile resources. Runtime code can combine a profile's
timing and style with target speed, terrain support, and IK constraints. A single clip is not enough
to determine how to climb a different staircase or turn at an arbitrary speed; contact semantics,
terrain scale, and transitions still need validation and sometimes hand tuning. This distinction
also appears in [Epic's motion-matching documentation](https://dev.epicgames.com/documentation/unreal-engine/motion-matching-in-unreal-engine): it indexes source poses and trajectories, then uses
procedural warping for gaps in coverage, rather than treating a source clip as a complete general
controller. The [phase-functioned locomotion research](https://www.research.ed.ac.uk/en/publications/phase-functioned-neural-networks-for-character-control/) likewise learns phase-conditioned
control from motion data and environmental information, not from one clip alone.

## Outside research and what it implies here

- [Kovar, Schreiner, and Gleicher, *Footskate Cleanup for Motion Capture Editing* (2002)](https://graphics.cs.wisc.edu/Papers/2002/KSG02/)
  treats a planted foot as a contact constraint, not a free-running periodic foot target. It also
  discusses avoiding knee pops while enforcing that contact. **Inference for this prototype:**
  merely keeping local foot height flat during stance will still look like sliding while the root
  is stationary; a real moving test needs a world-space foot plant.
- [Redfern and Schumann, *A model of foot placement during gait* (1994)](https://pubmed.ncbi.nlm.nih.gov/7798284/)
  reports that swing-foot velocity is near zero at heel contact and relates foot placement to the
  pelvis and opposite support foot. **Inference:** landing timing, pelvis travel, and support-foot
  position should be coordinated instead of tuned as unrelated sine curves.
- [Epic's Foot Placement plant settings](https://dev.epicgames.com/documentation/unreal-engine/API/Plugins/AnimationWarpingRuntime/FFootPlacementPlantSettings)
  expose separate controls for locking, ground distance, heel adjustment, and leg extension;
  [Epic's Game Animation Sample documentation](https://dev.epicgames.com/documentation/unreal-engine/game-animation-sample-project-in-unreal-engine)
  describes leg IK and offset-root/pelvis presentation. These are architectural references, **not
  permission to import Epic's UE-only sample assets into this Godot project** (see
  [the GASP asset review](../AGENT_TASKS/027_gasp_animation_assets_and_architecture_reference.md)).

## Recommended next experiment

First get a live visual verdict on the four flat modes, especially contact transitions and any
pelvis bob introduced by clearance. Their mesh checks establish shoe-to-flat-plane clearance but
not convincing weight transfer. For stairs, align clip phase and root travel to real tread geometry
before copying a full source pose; then add a mesh-versus-tread check and a controlled correction.
Extracting compact editable curves and contact intervals from the sampled data, so the modes can
work without their source clips, remains future work. No gameplay integration is justified yet.

The scene still cannot validate general terrain adaptation, turning, or reliable stair-shoe
contact. The moving root is a scripted path, not `Player` movement. Do not mistake a clean headless
joint/mesh result for a finished walk animation.

## Reading the up/down stair-course trace

Press **Spawn up + down stairs (3 m ahead)**. The lab automatically saves the selected gait's
final pose once per physics frame to `user://procedural_walk_course.jsonl` (the absolute path is
printed once in the Godot output). Captures are bounded and a new button press starts a new one.
For a compact report, run `python3 scripts/procedural_walk_trace.py PATH summary`; use `worst
--metric ankle --n 8` to locate abrupt foot motion, then `window --frame N --radius 4` to inspect
contacts, targets, pelvis correction, and joint deltas around it. `events` lists section/contact
transitions. Do not paste the raw JSONL into a chat; it can be large. The current Walk course is
shoe-clear but still fails its one-frame ankle-motion regression, so a clearance-only PASS does
not mean the stair gait is smooth (see task 034).

# 111 — The pale line down the centre back of the trousers (and the notch in the shirt hem)

**Status — Open. Not fixed.** A thin pale vertical line shows at the centre back of the villager trousers, from the belt buckle down into the
glute cleft, in most animations (walk, jog, sprint), most clearly from behind and slightly below. Two real defects were found and fixed on the way
(the body's skin crack, and a normal crease on the garments), the line is much weaker for the jog and sprint, and it is still visible on the walk.
Nothing is committed.

## How to see it

- Open `tests/manual/animation/hy_clip_viewer.tscn` (`godot --path . --windowed --screen 1 res://tests/manual/animation/hy_clip_viewer.tscn`).
  The reel lists the procedural clips only (`PROCEDURAL_ONLY` in `hy_clip_viewer.gd`); `HY_Walk_Masculine_v2` is reachable by name with `_select_clip`.
- The top bar has **Body** and **Shirt** checkboxes (new): untick both to see the trousers alone. **Gait variation** (Tweak panel, bottom right)
  can be set to 0 to hold the pose still.
- Camera: `_distance` 0.7–1.1, `_pitch` −0.35 (below), `_yaw` 0 (the run clips) or π (the HY walk: its back faces the other way; the walk faces the
  camera at yaw 0). Frames at 0, 0.25, 0.5, 0.75 of the clip. The line is faint, frame- and angle-dependent: clearest on `HY_Walk_Masculine_v2` at
  yaw π with the shirt off (it reads dark-on-dark there because the back is in shadow), and on `Run_Sprint_Casual_H3` / `Procedural_Jog` at yaw 0, pitch −0.35.
- The user sees it "while walking", on the butt area.

## What is known

- **It is the trousers' own shading, not the body.** With only the body shown: no line. With the body hidden (Body off): the line stays.
- **The geometry is closed.** A flat unshaded render colouring front faces green and back faces red shows all green, no gap, no inside face.
- **Not skin weights.** Boundary pairs across the seam differ by at most 0.07 (L1) in weight; exact duplicates all match.
- **Not the wear holes** (`imperfection` 0 changes nothing), **not the parallax weave** (`pom_near` 0 changes nothing), **not a texture seam** (the weave in
  `shaders/human_clothes.gdshader` is projected in object space on three axis planes, no UVs).
- **The normals have a V-shaped crease at the seam** (found with a view-space-normal debug shader): the trousers' seam vertices come in pairs
  ~0.4 mm apart (x = ±0.0002…±0.003) whose normals tilt ~45° away from each other (e.g. (−0.70, −0.01, −0.71) and (+0.69, −0.01, −0.72) at y 0.919;
  ±0.55 at y 0.876; ±0.45 at y 0.844; ±0.23 at y 0.853). They are not exact duplicates (so the exact-position weld misses them) and are not on an open
  boundary (a thin strip of triangles closes them), so boundary-based seam closing missed them too. In the normals view the crease is a thin bright line
  at the centre; after the fix below it is a faint trace.
- The trousers' vertex colour alpha is 1.0 above y ≈ 0.845 and 0.0 below it (shader: back faces with `hem < 0.03 && COLOR.a < 0.5` are discarded), and the
  red channel marks the belt (y > ~0.93). The line spans roughly the alpha-1 region, which may be a coincidence.
- The shirt (`@MeshInstance3D@6`) has a pale mark / small notch at the centre of its back hem; not looked into, probably the hem geometry.
- Mesh instance names in the reel avatar (`HumanAvatar.build({"gender":"male","clothes":"villager"})`): `male_body` (14,517 verts), `male_underwear`
  (hidden), `Eyes`, `Brows`, `Lashes`, `@MeshInstance3D@4` = trousers (1,825 verts), `@MeshInstance3D@5` = shoes (13,534), `@MeshInstance3D@6` = shirt (9,755).

## What was tried

| Try | Result |
|---|---|
| Weld skin weights of exact coincident vertices on `male_body` (`HumanRig.weld_skin_seams`) | **Kept.** Fixed a real crack down the body's lower back (60 seam copies had different weights, up to 0.30). Must run after `_smooth_hip_skin`, which re-splits them. |
| Close boundary pairs of garments (move to the midpoint, average normals/weights) | No change in the line. Reverted. |
| Snap every boundary vertex within 6 mm of x = 0 onto the plane | No change. Reverted. |
| Overlap the two rows by ±1.5 mm (script test on the trousers mesh) | No change. Not kept. |
| `HumanRig` garment normals: vertices within 6 mm of the middle plane with a neighbour within 1.5 mm whose normal differs by > 15° take the neighbourhood's mean normal (`soften_seam_normals`, called from `transfer_skin`) | **Kept.** Line clearly weaker on the jog and sprint, faint on the walk; the user says it is not fixed yet. |
| `Shirt` toggle also zeroes `covered_inset` of the other garments | **Kept.** With the shirt off the inset pulled the trousers in and showed holes at the waistband. |

## Current state of the code (uncommitted)

- `native/planet_crust/src/human_rig_native.{h,cpp}`: `HumanRig.weld_skin_seams(mesh)` (static, bound) and `soften_seam_normals` (internal, used by
  `transfer_skin`; `with_skin` has an optional normals argument).
- `characters/human_avatar.gd`: `body.mesh = _smooth_hip_skin(...)` then `HumanRig.weld_skin_seams(...)`.
- `tests/manual/animation/hy_clip_viewer.gd`: **Body** and **Shirt** checkboxes (`_show_body`, `_show_shirt`), Tweak panel moved to the bottom right.
- Both libraries were rebuilt; `scripts/humans_check.sh` passes in full. The user's double editor locks the double DLL: rename it to `locked_*.dll.bak` first.
  `planet_check` was not re-run.

## Ideas, in the order to try

1. **Look at the normals more closely at the line itself.** After the fix the pairs closest to the plane should share one normal; check the printed
   normals again (the probe is in the history: list vertices with |x| < 8 mm, z < −0.03, y 0.84–0.94 of `@MeshInstance3D@4`). The 15° / 1.5 mm / 6 mm
   thresholds may leave pairs that are further apart (the staggered rows are not paired one to one) or normals that are *correct per half* but meet at a
   real crease in the fitted shape.
2. **Tangents / the cotangent frame in the shader.** `human_clothes.gdshader` builds the weave's tangent frame from screen derivatives
   (`cotangent_frame`, `dFdx(VERTEX)`); across a row of vertices whose positions step by 0.4 mm that frame can flip for a pixel row. Try forcing `plane_fade`
   to 1 (plain cloth) or reading `NORMAL` only, to see whether the line is the weave's lighting.
3. **Rebuild the seam properly.** Stitch the two rows into one (merge the vertices of each pair into one vertex, drop the strip's degenerate triangles) in the
   garment build (`tools/blender/` makes the garment glbs; `characters/cloth_setup.gd` / `HumanRig.transfer_skin` is the runtime place), so there is no
   strip and no pair at all. This is the clean fix if (1) and (2) do not settle it.
4. **Vertex alpha / back-face discard.** Check the strip between the rows: its triangles may face inward (the shader keeps inside faces where alpha is 1 and
   discards them where it is 0). Colour them in a debug shader to see which triangles the line is made of.
5. The shirt's hem notch at the centre back, the stepped (staircase) lower edge of the dark waistband band, and the dotted speckle on the thighs at close
   range (the self-shadowed parallax) were seen along the way and are separate.

## Checks

- `godot --headless --path . res://tests/manual/animation/hy_clip_viewer.tscn` is a viewer; there is no automated check for this yet. A useful one:
  render the normals debug view of the trousers from behind and assert the centre column has no pair of neighbours whose normals differ by > 15°.
- `PATH=<dir with a godot shim>:$PATH scripts/humans_check.sh` must stay green (`HUMAN_AVATAR_CHECK`, `HUMAN_RIG_CHECK`, `GARMENT_TEST_*`).
- Rebuild both libraries after any C++ change (`scripts/build_native.sh`, `GODOT_CPP_DOUBLE=E:/Godot/cpp/godot-cpp-double GODOT_API_DOUBLE=E:/Godot/cpp/dump/extension_api.json scripts/build_native.sh --double`).

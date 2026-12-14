# 084 Photographed relief (parallax occlusion) on everything, not only trees

Status 2026-10-22: done for tree bark (six Poly Haven barks, 35ca1d6). Rules and the recipe are in
AGENTS.md ("Surface relief from photographs"). This file lists where to apply it next, in the order
I would take them. For each one: download the 1k diffuse + displacement, measure the real size in
metres, add a slot to an atlas (a new atlas per material family, not one huge one), sample it in
the shader with a mip from the distance, gate the march by distance, compare with the photograph,
check `--fps` and the visual baselines, write findings.

1. Rocks and cliffs (`flora_wind.gdshader` stone branch, `planet_cliff.gdshaderinc`): rock_wall_*,
   rock_boulder_*, mossy_rock, dark_rock, rocks_ground_*; triplanar sampling because rocks have no
   clean UV; the current stone is noise strata and looks the same everywhere.
2. Terrain scans (`planet_ground.gdshader`): the scans (`scan_gravel_*`, `scan_red_*`, `scan_leaf_*`)
   are already photographic; check they carry a height and that the parallax uses it. Candidates:
   forest_ground_*, forest_leaves_*, rocks_ground_*, sand and mud sets. User's sand look is theirs.
3. Birch and the remaining bark kinds: a birch photo; a second photo per kind so a huge trunk does
   not repeat; lichen and moss as an own layer over the photo.
4. Buildings and props (planks, plaster, concrete, metal): the `planks` branch of the plant shader
   and the prop materials.
5. Characters (skin pores, cloth weave, leather): needs the UV layout checked (stretch, seams,
   mirrored halves); a parallax of a few tenths of a millimetre is enough; normal maps may be the
   better tool here. Ask before touching the character shaders.
6. Tooling: a script that downloads a named Poly Haven material, reports its real size and builds
   the atlas slot (today the downloads and the slot list are by hand); WebP for the atlas to cut
   the repo size; a viewer scene for rocks like `bark_viewer`.

Measured costs to keep in mind: bark photos made the forest lab view GPU 15.5 -> 14.5 ms; the
procedural height it replaced cost more than a texture read. Do not add a per-pixel loop without a
distance gate.

## Done 2026-10-22: rocks (item 1)
`assets/textures/rock/rock_atlas.png` (+ .import), six Poly Haven rocks (rock_boulder_dry, rock_face_04,
rock_08, rock_06, rock_pitted_mossy, dark_rock_02; masonry walls were not used), built with
`tools/build_bark_atlas.gd --out=... --slots=...` (now generic). In `flora_wind.gdshader` the stone
branch uses `rock_sample`: the photo projected along the rock's three axes (no UV), weighted by the
surface normal, at its real size (`obj_scale`), a slot chosen from the mesh colour (dark, warm,
pale...) and a hash, the height as the screen-space bump. `rock_photo_on` = 0 returns the old noise
stone. Viewer: `tests/manual/world/rock_viewer.tscn -- --dist=9 [--procedural]`. The procedural
stone had cartoon crack loops and an even speckle; the photographed one has weathering, veins and
real stone colours. GPU in the forest lab view unchanged (14.6 to 15.2 ms). Full planet_check and
visual check pass. Not verified: rocks in the desert and snow biomes, the large cliffs of the
terrain (planet_cliff.gdshaderinc is separate), the stone of buildings.
Lesson: a tool script that errors in `_init` does not quit by itself (it hung 8 minutes): make
tools `quit()` on every path. Next in 084: the terrain scans / cliffs, birch, buildings.

## Procedural rocks (2026-10-23, autonomous run)
`tools/bark/rock_gen.py` (numba, 24 params) + `export_rock.py` -> `systems/world_gen/rock_fits.gd`;
`shaders/world/rock_bake.gdshader` (tiling GLSL), `RockBaker` (bake + make_array, same as the bark),
`PlanetWorld._bake_the_bark` now also bakes rocks. One rock fitted so far: rock_face_04 (slot 1: the brown
cracked rock); the other five slots keep the photographs. Baked tile vs photo: blocks of a similar size
cut by dark cracks with rubble along them; the tile reads as a more regular, sandier cousin of the photo
(whole-number block counts make the Voronoi grid-like; lighting halos on the crack rims were clamped).
In the rock viewer (`rock_viewer.tscn -- --dist=9 --baked`) the boulders look like the photographed ones.
Next: fit the other five rocks (rock_boulder_dry, rock_08, rock_06, rock_pitted_mossy, dark_rock_02)
with `rock_gen.py fit` (needs the photos' real sizes), export all, compare, then remove the atlas.

## Rocks, all six fitted (2026-10-23) - baked result NOT good enough, the game keeps the photographs
Fits (lit loss, 250 generations each): rock_boulder_dry 0.92, rock_face_04 0.99, rock_08 0.57, rock_06 1.22,
rock_pitted_mossy 0.84, dark_rock_02 0.71; exported with `export_rock.py` into `rock_fits.gd`. In the rock
viewer (`rock_viewer.tscn --dist=9 --baked` against the photographed rocks) the baked rocks show a visible
pixel mosaic (the 2.5 cm rubble layer and the grain at the tile's 0.2 cm/px) and a regular network of thin
cracks like a turtle shell; the photographs look far better. So `PlanetWorld` bakes the rocks only with
env `PLANET_PROCEDURAL_ROCKS=1`. To fix: remove the rubble layer from rocks that have none, bake at 2048
or filter the high frequencies, make crack networks irregular (vary `cell_cm` by zone), fit the rubble
layer only where the photo has it, and drive the crack width by distance. Same loop: change, refit, look.

## Soil and leaf litter (2026-10-23)
- forest_ground_05 (fine grained soil) and forest_leaves_03 fitted with the ROCK generator: wrong (big polygon
  cracks over fine grain; no leaves). The rock family does not span soil or litter.
- forest_leaves_03 fitted with the FLAKE generator in a litter configuration (`tools/bark/fit_litter.py`: cell
  0.8-6 cm, isotropic spacing, flake turn up to a full circle, no grooves or swelling): loss 0.76 and the
  picture (`E:/Temp/claude/ground_eval/litter_vs.png`) is a good match: overlapping small pointed leaves in
  every direction at the right size, with the large soft swells of light and dark. Saved in
  `tools/bark/fits/forest_leaves_03_litter.json` (the same 32 numbers, so `bark_bake.gdshader` draws it
  unchanged). Not in the game: the ground shader's litter (planet_ground `leaf_litter`, the `scan_leaf`
  scan) is a separate system and the ground look is the user's; wiring a baked litter tile as another
  `scan_leaf` is the next step, with a before/after in the forest view.
- Soil without leaves (forest_ground_05, fine speckle and tiny twigs) needs a speckle family (noise at
  two scales + sparse small bright pebbles + hair-thin twigs): not built.

## Wood planks (2026-10-23)
oak_wood_planks (1.2 m) fitted with the flake generator: a smooth gradient, nothing like the photo (horizontal
boards 15 to 20 cm wide with seams, long grain lines and growth-ring ovals, knots). Needs a board family:
boards (width, seam depth, per-board tone and offset) + grain (thin parallel lines with slow waves and
ring ovals around knots). The shader's existing `planks` branch (boards every 25 cm, grain noise) is
the starting point; fit its few numbers rather than rebuilding. Not done.
Order of what is left: board family (planks), speckle family (soil), ring family (palm), rounded
outlines (pine), cedar fibres, leaves (the plant leaf shader is procedural already: compare its veins and
outline with the photographs of leaves the user gave, and fit `leaf_cluster` numbers).

## Wood board family (2026-10-23): `tools/bark/wood_gen.py`
Horizontal boards with jittered seams, per-board tone, waving grain lines bent round knots (growth
rings), swell, fine and pore noise (20 parameters, numba, 0.02 s a picture); fit through rock_gen's loop.
First fit (loss 1.08): reads as oak planks: boards with seams, waving grain, ring ovals; too much large
blotchy swell (capped at 0.2 and refitting). Not in the game yet (needs GLSL + baker like the bark; the
building planks branch of the plant shader would take the baked tile).

Wood fits, three rounds: (1) swell uncapped: planks look right but blotchy (loss 1.08); (2) swell capped 0.2 and
knots free: one giant ring dominates (0.72, wrong); (3) knots capped: boards and waving grain right, still
blotchy (0.95). The lowest loss was the worst picture again. Swell now capped at 0.08 / 40 cm for the next
refit (queued by the next run). The fit's best number is not the best picture: keep every `_vs.png` and
keep the file of the fit I like (copy it to fits/<name>_good.json before refitting).

Wood, round 4 (swell capped 0.08): the picture finally reads as real oak boards: cathedral grain lines
that wave and bend, boards of different tones, fine pores; seams too thick and black and the tone spread
between boards too big (capped now at 0.55 / 0.3 for the next refit). Kept as
`tools/bark/fits/oak_wood_planks_wood_good.json` (+ `_good_vs.png`). Not in the game: GLSL port + a wood
baker for the building planks, and a colour ramp (export_fit's colour model works the same way).

Wood in the game's renderer (2026-10-23): `shaders/world/wood_bake.gdshader` (tiling GLSL), `WoodBaker`,
`wood_fits.gd` (from `export_wood.py`), `tests/manual/world/wood_bake_capture.tscn`. The baked tile
(`baked_oak_wood_planks.png`) shows five boards with seams, cathedral grain and knot rings: reads as wood but
as a stylised, embossed one: the grain lines are too regular and strongly contrasted (the lit view of a height
with sharp steps), the colour is flat (the photo's colour barely follows its height). Not wired into the
building planks yet. To improve: take the grain contrast from the photo's colour (a colour model on the
brightness of grain lines), soften the lines (grain_sharp lower), per-board colour shift, and a gradient
in the grain thickness.

## Status of the photo-to-procedural run (2026-10-23, end of the first autonomous stretch)
In the game: photographs everywhere (a fair comparison showed the procedural oak, pine and rocks are not as
good at close range). Procedural versions exist and are opt-in: oak + maple bark (`PLANET_PROCEDURAL_BARK=1`),
six rocks (`PLANET_PROCEDURAL_ROCKS=1`), wood boards (WoodBaker, not wired), leaf litter (fit only).
Tools: `tools/bark/` (generators: procedural_bark, rock_gen, wood_gen; fits: fit_bark, bark_perceptual,
fit_litter; exports: export_fit, export_rock, export_wood; limits.py), GLSL: bark_bake, rock_bake, wood_bake.
Best results: leaf litter (good match), wood boards (reads as oak), pine scale shapes; weakest: cedar, palm,
birch (no photo), soil speckle.
Next, by value: (1) the hybrid (photo base tile + procedural per-tree variation) which uses what each is good
at; (2) wire the litter and wood tiles where they have no photograph (a new `litter` layer in planet_ground,
building planks); (3) fit a colour model on lit RGB in the plant shader; (4) leaves (needs reference photos
downloaded: the user's leaf photos are not on disk).

## Soil generator (2026-10-23): `tools/bark/soil_gen.py`
Fine soil: clods + grain + dust at three scales, sparse pebbles, hair twigs, crumbs (16 parameters, numba 0.02 s).
First fit on forest_ground_05 (loss 0.66): dark speckled ground with pebbles: the right family, but the twigs
are bold straight sticks and the clod noise shows its grid. Twigs and pebbles capped and refitting. Not in the
game (the ground's soil layer is planet_ground's scans: a baked tile would be one more `scan_*`).
Soil, round 2 (caps tightened, loss 0.74): dark mottled ground, sparse small bright pebbles, a few twigs, close to
the photograph's character (`fits/forest_ground_05_soilgen_vs.png`, kept as `_soilgen_good.json`). The clod
noise still shows faint grid alignment (value noise on a square grid): rotate the lattice per octave to fix.
The soil family works; baking and wiring it as a ground scan is the next step if wanted.

Cliffs (2026-10-23): rock_wall_17 turned out to be a dry-stone WALL (rounded and rectangular stones in courses
with mortar gaps), not a natural cliff; my pick was wrong. The rock generator gave smooth plates cut by a few
long cracks: not a wall. A masonry family (courses of rectangles with random widths, per-stone tone, rounded
corners, mortar depth) would fit the building walls; natural cliffs should be fitted from rock photos with strata
(none of the six downloaded rocks has strong strata). Not built.

Masonry generator (`tools/bark/masonry_gen.py`, 15 parameters): first fit on rock_wall_17 (loss 1.52): the right
structure (courses, stones of different widths, mortar, rounded edges) but stones twice too big and too regular
(near rectangles of one size); sizes capped (course <= 22 cm, stone <= 38 cm, more variation forced) and refitting.
Masonry round 2 (loss 1.45, `fits/rock_wall_17_wall_vs.png`): stones now the right size and in courses with mortar,
but too regular (rectangular pillows of one shape) and the fit exploits the `chip` term for dark squares. Needs:
irregular polygon outlines (per-stone cut corners and a jittered edge), drop the chip squares, per-stone height
steps, mortar width variation. A brick-like wall for now, not a dry-stone one. Not in the game.
Masonry round 3 (wobbly outlines, no chips; loss 0.94): reads as a coursed stone wall with irregular stones and
mortar gaps (`fits/rock_wall_17_wall_good_vs.png`, kept as `_good`); still more regular than the photo's
dry-stone (stones of similar height inside a course, no tilted slabs). Good enough for building walls once baked
(GLSL port + baker like the wood: not done).

Refit with the detail loss (2026-10-23; rock_gen's own fit loop now has it too: it did not before, the first
"refit" repeated the old numbers): rock_face_04 0.95, rock_boulder_dry 1.02, rock_08 0.85, oak planks 1.62
(`fits/*_vs.png`, `refit_rocks_wood.png`). Rocks: the same smooth plates + cracks + rubble patches (the model, not
the loss, limits them: the photos have organic bulges and deep irregular cracks, the generator straight
Voronoi cracks). Wood: still has two near-black boards (board_tone and seam_depth exploited; caps wanted).
The detail loss fixed the "empty tile" exploit for flakes; the board exploit is a different one (the tone of a
whole board): add a per-board mean-tone term (the 10/50/90 percentiles of the 6 x 6 block means vs the photo).
Wood with the board-tone term (loss 1.12): no near-black boards any more, grain and ring ovals in two boards, but only
two boards across the tile (board_cm up to 40): capped at 10..24 cm and grain at 0.3..1.4 cm and refitting.
Soil with the detail loss: loss 0.83 (`forest_ground_05_soilgen_detail`).
Wood, capped (loss 1.16, `fits/oak_wood_planks_wood_detail_vs.png`): five boards of the right width (~19 cm) with
waving cathedral grain and ring ovals, boards of different tone, thin dark seams; the photograph's grain is darker
and denser and its tone varies WITHIN a board (the generator's boards are flat in tone, the tone jumps at the seams).
Saved as `oak_wood_planks_wood_good.json` (replacing the older one) for the baker. A within-board tone drift (a slow
noise along and across the board) is the next addition.
Wood with the within-board drift (loss 1.24): worse than the capped fit (1.16): the grain lines fade and the drift
takes over, with dark seam bands. The previous `oak_wood_planks_wood_good.json` (22 params file: first 20 used)
stays the wood to use; the drift parameters default to 0.15 / 30 cm there (add them to the GLSL port with the
fit's values).

## Status after the 2026-10-23 stretch (see 085 round 27 for the details)
- Bark: oak, maple and cedar procedural in the game; pine (plates), palm (rings) and the leaf litter have procedural
  versions behind opt-in switches (`PLANET_PROCEDURAL_PINE`, `_PALM`, `_LITTER`), the same GPU cost as the photographs;
  ash and birch (no photograph) have none that works.
- Rocks and cliffs: the rock generator (blocks + cracks + rubble) does not reproduce smooth lumps with creased valleys;
  a refit with its ranges tweaked gave a lower loss and a worse picture. They need a new model, not tuning.
- Wood: the buildings' planks are procedural in the plant shader already; the fitted board generator (`WoodBaker`) is
  not wired to buildings. Leaves: procedural in the plant shader already.
- Ground: the leaf scan can be replaced by the baked litter (opt-in); the red and gravel scans have no fit yet
  (soil_gen has a forest-soil fit only).
- Tools added: `measure_scale.py` (feature size and repeat spacing of a photograph: use it to cap scale parameters
  before a fit; it found the palm scale bug), the speckle floor rule (no height detail below about 8 px per cell in a
  parallax-mapped bake).

## Honest summary (2026-10-23, after the user asked "can we make it look like the assets?")
- Close enough to use: oak, maple, cedar bark (in the game); mottled boulders (rock slots 0-2, opt-in); cabin boards (opt-in).
- Close but short: pine plates (relief), palm rings and gravel chips (too clean), leaf litter (not seen on a real forest floor).
- Not working: ash (spikes vs straight ridges), layered rock, red soil (banded), birch (no photo).
- Rule learned: every surface family needs its own generator; where the family is missing, fitting only cheats the loss.
  Fine irregular detail (chipped edges, sand patches, leaf veins) will not match; "close at game distance" is the target.
- Fallback for the hard ones: a small photo base plus procedural variation (stochastic tiling, task 086): the atlas shrinks
  4-16x but does not go to zero.
- Untested: the gravel opt-in in a gravel area. Two lab views at seed 1337 (dune sand, and a red leaf-strewn soil at 0.7 m) never show the gravel scan; to test it pick a spot whose soil class is grey gravel (see the scan choice in `planet_ground.gdshader`, near line 560) or force `ratios` to the gravel layer with a debug uniform.

## Status at the end of the 2026-10-23 batch
- Opt-in procedural versions (env switches, all together cost nothing measurable, `planet_check` and `visual_check` pass):
  PINE (long flakes), ASH (long flakes), PALM (rings), LITTER, GRAVEL, RED (ground scans), WOOD (cabin boards), LUMPS (rock slots 0-2).
  In the game by default: oak, maple, cedar.
- Cliffs and leaves were already procedural. Not working: layered rock (slot 5), webbed rock (slot 3), pitted mossy (slot 4),
  birch / sakura-type smooth bark.
- Method that worked: flake generator forced long and thin + a size cap read off the object view + sliced Wasserstein loss
  (`SW_WEIGHT=0.5`) + the plain-square sheet (`compare_sheet.py`) read by eye, before any object view.

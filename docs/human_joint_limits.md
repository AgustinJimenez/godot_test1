# What the joints of a person allow

For any made movement (the lab's `docs/procedural_moves.md`). The check (`--moves-check`) measures the legs and the wrists in every frame of every show and fails over the limit.
All angles are of the thigh seen from the pelvis bone, not from the world: a pelvis tipped forward uses up the hip.

| Name in the check | What | Published | Limit in the check | Most in the climbs (32 of them) |
|---|---|---|---|---|
| `flexed` | hip, knee up to the chest | 128 ± 7 passive, about 111 to 120 active | 145 | 143, for about 0.1 s as the first foot comes over the edge |
| `flexed` (the other way) | hip, leg behind him | 17 ± 4 | about 36 | |
| `opened` | hip, knee out to the side | 33 ± 5, clinics use 40 to 45 | 55 | 49 |
| `twisted` | thigh turned in or out | 42 to 44, ± 9 | 55 | 48 |
| `folded` | knee | no source looked up; 160 is heel on the seat | 162 | 123 (159 as he lands from a leap) |
| `split` | between the two thighs, seen from the front | twice `opened` | 80 | 74 |
| `hams` | hip less 0.7 of the knee | 60 to 100 with a straight knee | 97 | 95 |
| `wrist` | from the line of the forearm to the line of the hand | 60 to 70 bent back by himself; pressed down by his weight about 90 (general knowledge, no good source found) | 105 | 97, just as a hand leaves or lands |

The limits are wider than the published means on purpose: the skeleton has one hip joint where a person also tips the pelvis a little, and a quick high step goes past what is comfortable. Aim for the published
column and use the limit only for a moment.

Not measured by the check, but held in the solver: the back rounds at most about 60 to 74 degrees from pelvis to chest (no good published figure found), leans aside at most 16, the pelvis at most about 27
to the side. Not measured at all: shoulders, elbows, ankles, neck.

`hams` is the one that is easy to forget: the muscle behind the thigh crosses hip and knee, so a leg that is straight out on a platform in front of him cannot have the trunk folded over it.

## What went wrong before, and what a person does

The climb once had the hip at 200 degrees and the thighs 98 apart, a frog. The feet and hands were where they should be; the hips were too low and the pelvis tipped 80 forward, so the legs had only sideways to go.

- First foot up: the pelvis stays fairly upright (35 to 40) and the back rounds. He leans away from that leg.
- Weight goes over the first foot **before** the second leaves the wall. That leg trails almost straight.
- The hips go up, and only then the second knee folds and the foot steps in under him, close to the first.
- He pushes up from a squat on both feet; hands that let go no longer hold the body down.

If the legs look wrong, look at the pelvis and the hips' height first.
- A flat hand cannot stay where it is while the shoulders pass over it: the wrist once folded to 168. The first hand steps on ahead (`HAND_NEXT`), so both are in front of him when he gets up. Lifting the
  wrist does not help, it lays the forearm flatter; the shoulders have to be behind the hands, or the hands further ahead.

## Sources

- Hip, passive, after the AAOS standards: https://pmc.ncbi.nlm.nih.gov/articles/PMC8167346/
- Hip, clinical and active: https://pmc.ncbi.nlm.nih.gov/articles/PMC2953281/
- Straight leg raise: https://d.lib.msu.edu/etd/20853/ and https://pmc.ncbi.nlm.nih.gov/articles/PMC4560017
- Wrist: https://pmc.ncbi.nlm.nih.gov/articles/PMC6535937/ and https://www.physio-pedia.com/Range_of_Motion_Normative_Values

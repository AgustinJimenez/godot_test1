# 106 - The parametric character from the editor to the planet

Goal (user, 2026-11-28): connect the character editor (tests/manual/humans/human_body_lab.gd) so the character is saved with all its changes, then go to the planet lab, create the planet, and walk the planet as that saved character.
Decisions (user): flow = Title "New Game" > the human editor with "Save and continue" > the planet start menu (new / saved planet) > the planet. In the planet the character is the full parametric human (skinned body, eyes, brows, lashes, hair, clothes) driven by the player's existing locomotion clips (retargeted onto the Mixamo-named skeleton, like x_bot). Clothes skinned, not cloth-simulated, at first.

## Pieces
1. Flow glue: title "New Game" opens the editor; the editor's "Save and continue" saves to `user://characters/<name>.json` (CharacterStore) and records the name in `PlayerProfile` (human_character); then changes scene to the planet lab (its start menu). The planet lab's player uses the profile.
2. `HumanAvatar` (characters/human_avatar.gd): builds a character node (skeleton + skinned body with the saved shape weights and skin material, eyes, brows, lashes, head hair, beard, body hair, clothes) from a CharacterStore state, no editor UI.
3. `PlayerBody` adopts that node as its character (a node, not a PackedScene: the meshes are generated) and rebuilds its modifiers / retargeted clips as `swap_character` does.
4. Checks: avatar builds from a saved state for both genders and every part exists; the player in the planet lab walks as the avatar (headless planet check) and a capture shows it.

## Progress
(see below, appended as stages land)

### Stage 1 (2026-11-28): flow, avatar body, player adopts it - DONE
- Title "New Game" now opens the human editor (`human_body_lab.tscn`, with `Engine` meta `character_editor_flow`); its "Save and continue to the planet" button saves the character (default name "player") with CharacterStore, sets `PlayerProfile.human_character` (saved in the profile cfg) and opens the planet lab's start menu.
- `CharacterStore` and `HairStyleStore` moved to `characters/` (game code no longer reads tests/).
- `characters/human_avatar.gd` (`HumanAvatar.build(state)`, `build_saved(name)`): rigged body with the six shapes on skeleton and meshes, face shapes, skin shader with the saved values and the face zones, underwear, generated eyes, brows and lashes on the head bone. About 150 ms. The skin's joint zones (knees, elbows, knuckles, nails) are off: the shader reads the skinned position, so rest-pose joint zones would slide when the character walks.
- `PlayerBody` adopts the avatar node (`_avatar`, `_character_is_avatar`): no catalog humanoid map or cosmetics, and it no longer lays the old default model's skin texture over it (that was the red / white patches in the first capture).
- `PLAYER_HUMAN_CHARACTER=<name>` env var plays as that saved character without touching the profile (tests, captures).
- Checks: `tests/manual/humans/human_avatar_check.gd` (PASS), `human_avatar_shot.gd` (a picture of a saved character). A planet-lab capture shows the saved character walking the planet (retargeted Mixamo-named skeleton, the player's own locomotion).
- Not done: stage 2 head hair, beard, body hair (HumanHair builds ~1 s on a worker thread, up to 170k hairs: needs a game LOD); stage 3 outfit (skinned garments); the avatar's joint-zone skin; hair sway in the game; `humans_check.sh` entry for the avatar check; a headless planet check that the player is the avatar.

### Stage 2 and 3 (2026-11-28): face shapes, hair and beard, outfit - DONE
- The rigged glb has only the six body shapes and its vertices are NOT in the body glb's order: the face shapes (80 in all) are carried onto the rigged mesh by matching each vertex to the body glb's vertex at the same place (0.1 mm; `HumanAvatar._with_face_shapes`, about 200 ms). A first version copied the bones and weights by index: invisible at rest, torn geometry as soon as the player animated it.
- Head hair and beard: one `HumanHair.build_arrays` from the saved style at game level 1 (35 % of the 170,000 hairs, 8 points a hair), the hair shader's saved colours, the scalp weights and lips to the skin. A character saved without a hair style is bald. Not done: the count learning (the editor rebuilds until it meets the target), hair sway, a threaded build (the build blocks about 0.3 s), `HAIR_LODS` by distance.
- Outfit: the saved outfit's garments skinned with the body's weights (`attach_skinned`), materials from `ClothSetup` (moved to `characters/`), the underwear hidden under them. Meta on the avatar: `human_outfit`, `human_footwear_lift` (not applied to the player's height yet). Not done: GPU cloth simulation in the game, the joint wear zones, the body hair.
- A planet-lab capture shows the saved male (curly hair, moustache, villager clothes) walking the planet.
- Note for the next person: `tests/manual/humans/human_avatar_shot.gd --pose` does not apply its pose (the bones stay at rest); use the planet capture or fix it before trusting it for skinning checks.

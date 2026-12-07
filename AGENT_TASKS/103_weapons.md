# 103 weapons: stick, pistol, machine gun

Status: working and in the suite (`WEAPONS_RESULT PASS`, `tests/manual/weapons/weapons_check.tscn`).

- Models: `tools/blender/make_weapons.py` (Blender 5.2 headless: `blender -b -P tools/blender/make_weapons.py [-- stick pistol machine_gun]`) writes
  `assets/models/weapons/{stick,pistol,machine_gun}.glb`; previews go to `tools/blender/weapon_previews/`.
- Items: `items/stick.tres` (melee 24, range 1.6), `items/pistol_9mm.tres` (semi-auto, 25), `items/machine_gun.tres` (automatic, 14 dmg, 30 rounds, 0.085 s, spread 1.1 deg, recoil 0.008).
  Both firearms are `PistolWeapon` rigs under the camera (`WeaponRig`, `MachineGunRig`), `automatic`/`spread_degrees`/`recoil_pitch` exports; the HUD counter follows the one that is out.
- Player: `firearms` array, `firearm_out()`, `is_firearm_item()`; the hand model shows in third person for every weapon (`body.set_equipped_item`).
  Melee now starts from the chest along the look direction (`MeleeWeapon.attack_from`, `MELEE_ORIGIN_HEIGHT`): the animated head had swung 40 degrees away at contact.
- Pickups in `levels/nature/nature_environment.tscn` and `levels/test_room.tscn`.
- Surfaces use SPOM (user rule): `shaders/weapon_spom.gdshader` (object-space height field: wood rings, brushed steel, polymer stipple, leather pores, peened brass; ray-marched
  with its own sun shadows), materials in `materials/weapons/*.tres`, mapped onto the GLB materials through `_subresources` in the `.glb.import` files (re-exporting keeps the names).
- Open: third-person hand grips (`held_*` in the three items) are rough; the viewmodel hip/aim positions and muzzle flashes are estimates; add the items to `items/gameplay_items.tres`;
  other pre-existing flat materials (ammo box etc.) still lack SPOM.

## Reference pass (real weapons)
Compared with Wikimedia Commons photos (a Glock 17 side view, an MP5, a bo staff drawing) and rebuilt from their proportions:
- Pistol: the slide, one-piece frame, sloped grip, squared guard, wide floorplate and eight cut serrations now follow a Glock 17 profile read from the photo (`profile()` helper in `make_weapons.py`, pixel to metre `k`).
- Machine gun: now an MP5 layout (stamped receiver, long handguard, hooded front sight, drum rear sight, banana magazine, sloped grip + guard, strut stock).
- Stick: golden hardwood, slight taper, fewer leather wraps (the old ring-shaped "knots" are gone).
- Polymer is matte black with a fine stipple (`specular_amount` 0.15 in `weapon_spom.gdshader`).
- Still different from the real ones: no markings/text, no fire-control details, the stick is a short bo (0.95 m, a real one is about 1.8 m).

## Held grips (2026-12-03)
The weapons are held by `Item.held_fit` (1 firearm, 2 staff; 0 = the old manual `held_position` / `held_rotation_degrees`) and `held_grip_point` (the grip in the model's own space): `PlayerBody._fit_held_model`
puts the grip at the centre of the right hand's knuckles and orients the model on the character's axes (firearm: muzzle forward, up up; staff: its leather end down, tilted 12 degrees forward), from the skeleton's
CURRENT pose, once at equip and again the first time the character stands idle (so it reads the arm as it hangs). It therefore fits any rig (the stock one and the Mixamo humans); the fixed rotations tuned on the stock rig
pointed up on the Mixamo one. Look at them with `tests/manual/weapons/weapons_grip.tscn` (windowed; `WEAPON=pistol_9mm|machine_gun|stick`, `GRIP_USE_ITEM=1` the item's pose from the right, front, behind, left and above;
without it the 24 axis-aligned orientations; `GRIP_ROT=0,180,180` a grid of offsets). Run it with PLAYER_HUMAN_CHARACTER unset to see the saved character.

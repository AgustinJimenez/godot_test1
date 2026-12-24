# 107 - Enemies: damage, weapons, AI, zombies and wild animals

Goal (from the user): an enemy system from the damage system and weapon properties to the enemies themselves (generated 3D zombies and wild animals),
their AI and attacks, using the animation packs we have or ones found online. Nothing here is committed unless the user asks.

## What the repo already had
- `components/health.gd` (a pool), `npc_controller.gd` (disposition and behaviour enums), `perception.gd`, `melee_weapon.gd`, `effects/damage_hit_effect.gd`,
  `actors/npcs/humanoid_actor/` (one hard-wired Mixamo humanoid chaser) and the weapons (`actors/player/weapon_pistol.gd`, melee through `player.gd`).
- Animation packs: UAL1 (`Death01`, `Hit_Chest`, `Hit_Head`, `Jog_Fwd_Loop`, `Sprint_Loop`, `Punch_*`, ...), UAL2 (`Zombie_Idle_Loop`, `Zombie_Walk_Fwd_Loop`,
  `Zombie_Scratch`, `Hit_Knockback`, `Melee_Hook`, ...), the Mixamo action pack (idle, walking, running, hard landing). No animal animations anywhere.
- Online: Quaternius packs (CC0) exist (Zombie Apocalypse Kit with dogs, LowPoly Animated Animals = farm animals), but the pages hand out downloads through
  interactive buttons and OpenGameArt answers 403 to scripts, so they cannot be fetched from here. The animals are therefore generated in Blender
  (a pack dropped into the project later can be imported through the same EnemyDef route).

## Design
- **Damage**: `DamageInfo` (amount, type, zone, source, point, normal, direction, knockback, stagger), `Health.apply_hit()` (resistances by type, armour, head/limb
  multipliers read from the hit height, `hit` signal, `last_hit`). `Health.apply_damage()` stays for plain loss and healing.
- **Weapon properties**: `WeaponStats` resource (damage, type, range, fall-off, rpm, pellets, spread, penetration, knockback, stagger, noise, magazine). The pistol /
  machine-gun script takes an optional `stats` (else its old exports), fires pellets, passes through bodies and makes noise; melee builds a `DamageInfo` with
  knockback and flinch. `EnemyNoise.emit()` lets enemies hear shots and fights.
- **Enemy data**: `EnemyDef` (body, movement, senses, temperament, attacks, flinch, flee, alert radius, loot) and `AttackDef` (reach, cone, contact/recover times,
  cooldown, lunge, knockback). One `.tres` per kind.
- **AI** (`systems/enemies/enemy.gd`): awareness meter (sight cone + line of sight, hearing, smell, being hurt), states IDLE / WANDER / INVESTIGATE / CHASE / STALK /
  ATTACK / STAGGER / FLEE / SEARCH / DEAD; temperaments HUNTER (zombies), TERRITORIAL (boar, bear), PREDATOR (wolf: stalk, pounce, flee when hurt), SKITTISH (deer).
  Packs and hordes alert each other. Steering uses the navmesh when there is one, feelers when there is not. "Up" comes from gravity (planet ready).
- **Visuals**: `EnemyVisual` maps logical clip names (idle, walk, run, stalk, hit, death, attack names) to whatever AnimationPlayer the body has.

## Status
- [x] Damage layer + weapon stats + noise, checked by `tests/manual/enemies/damage_check.gd`; weapons check still passes.
- [x] Enemy brain, factory, defs, checked by `tests/manual/enemies/enemy_ai_check.gd` (chase, hurt, kill, noise, flee, territory, provoke, stalk, wounded flee).
- [x] Zombies: generated humans (`ZombieAppearance`: HumanAvatar, the skin shader's new `decay` / `gore` parameters, the peasant or villager outfit, UAL1/UAL2 clips retargeted: Zombie_Idle, Zombie_Walk_Fwd, Jog_Fwd, Sprint, Zombie_Scratch, Melee_Hook, Punch_Cross, Hit_Knockback, Death01). Defs: walker, runner, brute. Four variants are built once (1.3 s each) and copied.
- [x] Wild animals: `tools/blender/make_animals.py` (skin-modifier body from a joint graph, 25-bone rig, auto weights, painted coat, clips idle / walk / stalk / run / attack_bite / attack_pounce / attack_gore / attack_swipe / hit / death) -> `assets/models/animals/{wolf,boar,bear,deer}.glb`; defs wolf (predator), boar and bear (territorial), deer (skittish). Look: smooth painted-vertex-colour bodies, not fur yet.
- [x] Enemy lab `tests/manual/enemies/enemy_lab.tscn` (navmesh, stand-in target, `--clip=` and `--sheet=` to look at any clip), enemy `.tres` files from `tools/enemies/make_enemy_defs.gd`.
- [x] Weapon stats `.tres` (`items/stats/`, written by `tools/enemies/make_weapon_stats.gd`): pistol and machine gun wired into `player.tscn`, stick through `Item.weapon_stats`, fists through `Player.FISTS_STATS`, knife file ready. A melee swing and a shot use the stats' type, knockback, flinch and noise.
- [x] Player hit reactions: an enemy blow calls the player's own `hit()` (stagger, fall when hard) and `Health.apply_hit`; the HUD hurt flash fires as before.
- [x] Enemy health bars (`WorldHealthBar` now works for `Enemy`), loot (`Enemy.loot_dropped` -> `EnemySpawner` makes `ItemPickup`s), `EnemySpawner` (weights, ring placement along the spawner's own up, cap, respawn, despawn).
- [x] Playable `levels/enemy_arena.tscn` (real Player with pistol, machine gun, stick, ammo, bandages; zombies, wolf pack, boars, bears, deer) and `tests/manual/enemies/enemy_arena_check.tscn` (real player: the pistol's stats hurt a zombie, the shot is heard 30 m away, a zombie hurts and staggers the player, a spawner fills and drops loot).
- [x] Fur shader (`shaders/animal_fur.gdshader`): painted coat + strand pattern + derivative bump + rim. No self-shadowed parallax yet (the animals have no UVs, so no tangent frame): add UVs in `make_animals.py`, then POM like the other project shaders.
- [x] Planet integration, first version: `systems/enemies/planet_enemies.gd` (`PlanetEnemies`) keeps up to 14 enemies in a ring 55-150 m round the player, picked by the biome under the spawn point (`PlanetWorld.ground_at` gives height, wetness and biome: forests wolves / boars / bears, meadows deer, rocky bears, snow wolves, ...) and the hour (zombies weigh 0.35 by day, 3.0 by night), skips water, removes enemies beyond 230 m, shifts them with the world when it recentres (every 2 km), turns drops into pickups. On by default in plain play of `planet_lab.tscn` (the world the title screen > editor > "Save and continue" starts), off in its automated checks and `--shot`; `-- --enemies` forces it on, `-- --no-enemies` off (the lab adds it after `loaded`). Cost measured windowed on a 6 km planet, uncapped: 76 fps without them, 74 fps with 8-10 alive (process 30.4 -> 31.7 ms), draw calls 46 -> 47. Checked windowed on a 6 km planet: 14 spawned in forest and meadow, standing on the real ground, 60 fps. Aids: `ENEMIES_LOG=1`, `ENEMIES_NEAR=1`, `ENEMIES_SHOT=path` (+ `ENEMIES_SHOT_AFTER`).
- [x] Lint: the project's pinned gdtoolkit 4.5.0 (installed in a throwaway venv, not in the repo or any shared Python) reports **no problems** on everything new (`systems/enemies`, `components/damage_info.gd`, `weapon_stats.gd`, `health.gd`, `melee_weapon.gd`, `world_health_bar.gd`, `levels/enemy_arena.gd`, `tests/manual/enemies`, `tools/enemies`) and on my edits in `weapon_pistol.gd`, `player.gd` and `item.gd`. The lines that remain flagged in those three files, and `player.gd`'s file length, are the user's own uncommitted changes. The new files were run through `gdformat` (tabs, 100 columns). It also found a real bug: `make_enemy_defs.gd` never applied the wolf / boar / bear / deer hearing ranges (unused parameters), fixed.
- [x] Navigation without a navmesh: `Enemy._avoid_obstacles` follows walls (picks the clearer side, commits to it ~1.4 s, sidesteps until the line to the goal is clear); `enemy_ai_check` has a 16 m wall between a zombie and the player and the zombie gets round it.
- Saving: enemies are **not saved on purpose** (like the planet's own fauna): the population is re-derived from biome and hour every time, nothing in the world depends on a particular enemy, and the world-changes store (075) is still only a design. Revisit if a quest needs a named enemy to persist.
- [ ] Planet, still open (the navmesh is replaced by the local steering above, which has not been run against real planet obstacles such as trees and cliffs): no navmesh on the planet, the planet's own fauna (the native `PlanetFauna` deer and rabbits) still wanders beside them, performance with a full 14 enemies fighting near the player (only 8-10 idle ones measured).
- [x] Sounds: `tools/audio/make_enemy_sounds.py` synthesises 67 clips (`assets/sfx/enemies/`, 11 MB, seeded variants: zombie groans / rasps / death, wolf whine / howl / snarl, boar grunt / squeal / snort, bear roar / grunt / swipe, deer snort / call, flesh hits, swipes, body falls; no samples, no licences). `EnemyDef.sounds` / `voice_pitch` / `voice_range`; `Enemy` has a Voice and an Effects `AudioStreamPlayer3D`: idle calls now and then when the player is within range, an alert cry when it finds the target (CHASE / FLEE / STALK from a calm state), attack wind-up, hurt, death + the body falling 0.6 s later, blow impacts. Checked numerically (no clipping, plausible pitches) and by `enemy_defs_check` (every file loads, a sound plays during the fight); **I could not listen to them**: judge them by ear and tell me which to retune.
- [x] Foot sliding, first pass: `make_animals.py` estimates the ground speed each gait clip covers (`<species>.gait.json`: foot sweep 2 L sin A over the stance time) and the defs carry `walk_clip_speed` / `stalk_clip_speed` / `run_clip_speed`; the AI plays the clip at real speed / clip speed (0.4-2.4x), walk and stalk speeds were lowered toward the clips'. An estimate, not a measurement of the feet: check by eye.
- [x] Zombie hair (editor presets, dirty and greying, cheapest LOD), blood (`BloodDecal`: ground splats on hits, a growing pool under every corpse), ZombieAppearance variants built on a worker thread after the planet has loaded (building them during loading stretched it from 6 to 15 s; zombies join ~14 s in), root-bone offsets in the animal clips fixed (death/crouch/pounce went the wrong way: dead animals hovered, then sank; now they lie on the ground).
- [x] Ranged enemy: `AttackDef.Kind.PROJECTILE` + `EnemyProjectile` (ballistic lob, leads a moving target, swept ray so it cannot tunnel, `DamageInfo.Type.ACID`, splash decal) and the `zombie_spitter` (UAL2 OverhandThrow, spits from 5-16 m, claws up close); in the planet and arena spawn tables; `enemy_ai_check` #9 checks it hurts from range and stays back.
- [ ] Polish: animal heads and ears, IK feet, a fur with real parallax, zombie hair, more kinds (crows, snakes), dismemberment, more ranged kinds (an archer, a thrower).

## Rush test (stress and feel)
`godot --path . --windowed res://levels/enemy_arena.tscn -- --rush` starts all 21 enemies hunting the standing player and logs fps, how many are within 12 m / attacking, and the player's hp every 2 s. First run showed a real AI flaw (a chasing enemy gave up after `lose_interest_time` even while still walking to the last known place, so zombies 60 m off never arrived): now it gives up only after reaching the last known place and finding nothing (or after 5x the time). After the fix: the first enemies arrive at 8 s, 7 within 12 m and 5 attacking at 14 s, the player (standing still, 100 hp) dies at 16 s, the frame rate holds at 60 (vsync) throughout.

## Known limits
- Animals are procedural and stylised (smooth skinned bodies, painted vertex colours, a fur shader without parallax): simple heads, ears and tails. The gaits are FK keyframes, not IK, so feet slide a little.
- Navmesh steering is used when the map has regions, feelers when it does not; the planet has no navmesh yet.
- `Perception`-style sight uses the enemy's own cone and a world-layer ray; it is not yet tied to the planet's day/night or weather.
- The zombies' cloth is not simulated (garments follow the skeleton).
- Run the checks below before and after changes; `enemy_defs_check` also fights every def for 10 s.

## Run
- `godot --headless --path . res://tests/manual/enemies/damage_check.tscn` -> DAMAGE_CHECK PASS
- `godot --headless --path . res://tests/manual/enemies/enemy_ai_check.tscn` -> ENEMY_AI_CHECK PASS
- `godot --headless --path . res://tests/manual/enemies/enemy_defs_check.tscn` -> ENEMY_DEFS_CHECK PASS (every def builds, has its clips, fights, dies)
- `godot --headless --fixed-fps 60 --quit-after 3600 --path . res://tests/manual/enemies/enemy_arena_check.tscn` -> ENEMY_ARENA_RESULT PASS (the real player against the enemies)
- `godot --headless --path . res://tests/manual/enemies/enemy_arena_smoke.tscn` -> ARENA_SMOKE PASS
- `godot --path . res://levels/enemy_arena.tscn` to play against all of them
- `godot --path . --windowed res://tests/manual/enemies/enemy_lab.tscn -- --enemy=wolf,zombie_walker --count=4` to see and fight them (K kills, Space shoots the nearest, N makes a noise)
- `godot --headless --fixed-fps 60 --quit-after 1800 --path . res://tests/manual/weapons/weapons_check.tscn` -> WEAPONS_RESULT PASS

- [x] Wayfarer outfit (blue hooded robe, cowl with a down hood and a bag strap, belt with satchel and dagger, trousers, boots; `outfits/wayfarer.json`, recipes robe / cowl / wayfarer_belt, `accessories` and `dagger` recipe options in fit.py) passes garment_check on both bodies; `wayfarer_staff` item (make_weapons.py); one of the four zombie variants wears it.

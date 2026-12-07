class_name WeaponStats
extends Resource
## What a weapon does to a target, as data: one resource per weapon (or per ammo type),
## read by the pistol, the machine gun and melee swings alike. Enemies' attacks use the
## same numbers (AttackDef carries the subset it needs), so a claw and a rifle are tuned in one
## vocabulary.

@export var display_name: String = ""
@export var damage: float = 25.0
@export var damage_type: DamageInfo.Type = DamageInfo.Type.BULLET
## Maximum reach (m): a hitscan ray's length, a melee swing's reach.
@export var weapon_range: float = 40.0
## Distance (m) up to which the full damage applies; past it the damage falls off linearly to
## `falloff_scale` at the range.
@export var falloff_start: float = 20.0
@export_range(0.0, 1.0, 0.01) var falloff_scale: float = 0.5
## Shots per minute (a full-auto weapon's cyclic rate; a pistol's best trigger rate; a melee swing's
## chain rate).
@export var rounds_per_minute: float = 170.0
## Pellets per shot (a shotgun fires several, each with the full damage times
## `pellet_damage_scale`).
@export var pellets: int = 1
@export var pellet_damage_scale: float = 1.0
## Half-angle (degrees) of the cone each pellet leaves in.
@export var spread_degrees: float = 0.0
## How many bodies one bullet passes through (0 = stops at the first).
@export var penetration: int = 0
## Speed (m/s) the target is pushed, and seconds it flinches.
@export var knockback: float = 0.0
@export var stagger: float = 0.0
## How far the shot is heard (m): enemies within it turn to the sound. 0 = silent (a knife, a bow).
@export var noise_radius: float = 0.0
## Rounds in a magazine (0 = not a magazine weapon) and seconds to reload one.
@export var magazine_size: int = 0
@export var reload_seconds: float = 1.4


func fire_interval() -> float:
	return 60.0 / maxf(rounds_per_minute, 1.0)


## Damage at `distance` (m), after the fall-off.
func damage_at(distance: float) -> float:
	if distance <= falloff_start or weapon_range <= falloff_start:
		return damage
	var t := clampf((distance - falloff_start) / (weapon_range - falloff_start), 0.0, 1.0)
	return damage * lerpf(1.0, falloff_scale, t)


## The blow one pellet / one swing delivers at `distance`.
func make_hit(
	distance: float, point: Vector3, surface_normal: Vector3, direction: Vector3, from: Node = null
) -> DamageInfo:
	var scale := pellet_damage_scale if pellets > 1 else 1.0
	return (
		DamageInfo
		. make(damage_at(distance) * scale, damage_type, from)
		. at(point, surface_normal, direction)
		. pushing(knockback, stagger)
	)

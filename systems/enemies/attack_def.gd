class_name AttackDef
extends Resource
## One attack an enemy can perform: how far it reaches, what it does, and when in its animation the
## blow lands.
## An enemy owns a list of these and picks one that is in range and off cooldown (weighted).

enum Kind { STRIKE, POUNCE, PROJECTILE }

@export var attack_name: StringName = &"strike"
@export var kind: Kind = Kind.STRIKE
## The animation clip (logical name in the enemy's clip map) played for the attack.
@export var clip: StringName = &"attack"
@export var damage: float = 10.0
@export var damage_type: DamageInfo.Type = DamageInfo.Type.CLAW
## Reach (m) from the enemy's body to the target's body; the blow only lands inside it at the moment
## of contact.
@export var reach: float = 1.4
## Not used closer than this (a pounce needs room to leap).
@export var min_range: float = 0.0
## Half-angle (degrees) of the cone in front the blow lands in.
@export_range(5.0, 180.0, 1.0) var cone_degrees: float = 60.0
## Seconds of wind-up before the blow lands (it turns to face the target during this), and after it
## lands before the enemy acts again.
@export var contact_time: float = 0.5
@export var recover_time: float = 0.5
## Seconds before this attack can be used again.
@export var cooldown: float = 1.5
@export var knockback: float = 2.0
@export var stagger: float = 0.3
## POUNCE: speed (m/s) of the leap forward between the start and the contact.
@export var lunge_speed: float = 0.0
## PROJECTILE: the speed (m/s) of the lobbed blob and the gravity on its arc (the damage is on
## contact).
@export var projectile_speed: float = 14.0
@export var projectile_gravity: float = 12.0
## Relative chance when several attacks are possible.
@export var weight: float = 1.0
## How far the sound of the blow carries (m).
@export var noise_radius: float = 6.0


func total_time() -> float:
	return contact_time + recover_time

class_name DamageInfo
extends RefCounted
## One hit, described: how much, what kind, where, from whom and how hard it pushes.
## Weapons and enemy attacks build one and hand it to Health.apply_hit(); everything
## downstream (resistances, headshots, hit reactions, knockback, blood, alerts) reads
## the same description instead of a bare number.

enum Type { BLUNT, SLASH, PIERCE, BULLET, CLAW, BITE, FIRE, FALL, GENERIC, ACID }
enum Zone { BODY, HEAD, LIMB }

var amount: float = 0.0
var type: int = Type.GENERIC
var zone: int = Zone.BODY
## Whoever caused it (the player, an enemy, a trap): enemies turn on it.
var source: Node = null
var position := Vector3.ZERO  ## world point of the hit
var normal := Vector3.UP  ## surface normal there (blood and decals face it)
var direction := Vector3.ZERO  ## the way the blow travels (knockback goes along it)
var knockback: float = 0.0  ## speed (m/s) the target is pushed along `direction`
var stagger: float = 0.0  ## seconds the target flinches and cannot act
var critical := false  ## a headshot or a backstab: set by whoever scored it


static func make(damage: float, damage_type: int = Type.GENERIC, from: Node = null) -> DamageInfo:
	var info := DamageInfo.new()
	info.amount = damage
	info.type = damage_type
	info.source = from
	return info


func at(
	point: Vector3, surface_normal: Vector3 = Vector3.UP, along: Vector3 = Vector3.ZERO
) -> DamageInfo:
	position = point
	normal = surface_normal
	direction = along.normalized() if along.length() > 0.0 else Vector3.ZERO
	return self


func pushing(speed: float, flinch_seconds: float = 0.0) -> DamageInfo:
	knockback = speed
	stagger = flinch_seconds
	return self


func is_ranged() -> bool:
	return type == Type.BULLET or type == Type.PIERCE


static func type_name(damage_type: int) -> String:
	return String(Type.keys()[clampi(damage_type, 0, Type.size() - 1)]).capitalize()


## A copy of this blow for one particular contact (the same amount, type, source and push, at
## `point`).
func duplicate_at(point: Vector3, surface_normal: Vector3, along: Vector3) -> DamageInfo:
	var copy := DamageInfo.make(amount, type, source)
	copy.zone = zone
	copy.critical = critical
	copy.at(point, surface_normal, along)
	return copy.pushing(knockback, stagger)

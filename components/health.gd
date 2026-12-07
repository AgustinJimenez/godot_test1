class_name Health
extends Node
## Reusable hit-point pool. Add as a child named exactly "Health" of any
## damageable body; weapons find it with get_node_or_null(^"Health"), the
## same discovery trick the interact ray uses for Interactable.
##
## apply_damage(amount) is the plain pool (healing items, scripts). Anything that can
## describe a blow goes through apply_hit(DamageInfo): resistances by damage type,
## armour, headshot / limb multipliers, then the same pool.

signal changed(current: float, max_value: float)
signal damaged(amount: float)
## Every blow that went through apply_hit(), after the multipliers; `applied` is what the pool lost.
signal hit(info: DamageInfo, applied: float)
signal died

@export var max_health: float = 100.0
@export_group("Hit rules")
## DamageInfo.Type -> multiplier. 0 = immune, 0.5 = resists, 2 = weak. Missing types count 1.
@export var resistances: Dictionary = {}
## Flat damage taken off every blow (before the pool): a hide, a helmet. A blow never goes below 1
## unless a resistance makes it 0.
@export var armor: float = 0.0
@export var head_multiplier: float = 2.0
@export var limb_multiplier: float = 0.75
## Height above the body's origin where the head starts (m): the zone of a hit is read from its
## height.
@export var head_height: float = 1.5
## Height below which a hit counts as a limb (m).
@export var limb_height: float = 0.55

var current: float
var last_hit: DamageInfo


func _ready() -> void:
	current = max_health


func is_dead() -> bool:
	return current <= 0.0


func apply_damage(amount: float) -> float:
	if is_dead() or amount <= 0.0:
		return 0.0
	var applied := minf(amount, current)
	current -= applied
	damaged.emit(applied)
	changed.emit(current, max_health)
	if current == 0.0:
		died.emit()
	return applied


## The zone of a world point on this body, from its height above the body's origin.
func zone_for_point(point: Vector3) -> int:
	var body := get_parent() as Node3D
	if body == null:
		return DamageInfo.Zone.BODY
	var height := point.y - body.global_position.y
	if height >= head_height:
		return DamageInfo.Zone.HEAD
	if height <= limb_height:
		return DamageInfo.Zone.LIMB
	return DamageInfo.Zone.BODY


## What this body would lose to `info` (no state change): the multipliers, resistance and armour
## applied.
func damage_for(info: DamageInfo) -> float:
	var zone_scale := 1.0
	match info.zone:
		DamageInfo.Zone.HEAD:
			zone_scale = head_multiplier
		DamageInfo.Zone.LIMB:
			zone_scale = limb_multiplier
	var resistance: float = float(resistances.get(info.type, 1.0))
	if resistance <= 0.0:
		return 0.0
	return maxf(info.amount * zone_scale * resistance - armor, 1.0)


## A described blow. Returns the hit points the pool lost (0 if dead, immune or nothing).
func apply_hit(info: DamageInfo) -> float:
	if is_dead() or info == null or info.amount <= 0.0:
		return 0.0
	if info.position != Vector3.ZERO and info.zone == DamageInfo.Zone.BODY:
		info.zone = zone_for_point(info.position)
	last_hit = info
	var applied := apply_damage(damage_for(info))
	hit.emit(info, applied)
	return applied


## Restores up to `amount`; returns how much was actually restored
## (0 means the target was already full — callers can refuse to consume).
func heal(amount: float) -> float:
	if is_dead():
		return 0.0
	var restored := minf(amount, max_health - current)
	if restored > 0.0:
		current += restored
		changed.emit(current, max_health)
	return restored

class_name MeleeWeapon
extends Node
## Forgiving short-range damage query shared by fists and held melee items.

const DAMAGEABLE_MASK := 1 << 2

@export var hit_radius: float = 0.55
## What a blow does besides the damage: how fast it pushes the target (m/s) and how long it makes it
## flinch (s).
@export var default_knockback: float = 2.5
@export var default_stagger: float = 0.3
## How far a swing that connects is heard (m).
@export var hit_noise_radius: float = 8.0


func attack(camera: Camera3D, damage: float, attack_range: float) -> bool:
	return attack_from(
		camera.get_world_3d(),
		camera.global_position,
		-camera.global_transform.basis.z,
		damage,
		attack_range
	)


## The same query from an explicit `origin` along `forward`: the player aims a swing from a steady
## point (the chest) along where it looks, not from the animated head, which has
## swung 40 degrees down and sideways by the time the blow lands.
func attack_from(
	world: World3D,
	origin: Vector3,
	forward: Vector3,
	damage: float,
	attack_range: float,
	damage_type: int = DamageInfo.Type.BLUNT,
	source: Node = null,
	stats: WeaponStats = null
) -> bool:
	if damage <= 0.0 or attack_range <= 0.0:
		return false
	var shape := CapsuleShape3D.new()
	shape.radius = hit_radius
	shape.height = attack_range + hit_radius * 2.0
	var query := PhysicsShapeQueryParameters3D.new()
	query.shape = shape
	query.transform = Transform3D(
		Basis(Quaternion(Vector3.UP, forward)), origin + forward * attack_range * 0.5
	)
	query.collision_mask = DAMAGEABLE_MASK
	query.collide_with_areas = false
	query.collide_with_bodies = true
	var hits := world.direct_space_state.intersect_shape(query, 8)
	var nearest: Node3D
	var nearest_distance := INF
	for hit in hits:
		var collider := hit.get("collider") as Node3D
		if collider == null:
			continue
		var distance := origin.distance_squared_to(collider.global_position)
		if distance < nearest_distance:
			nearest = collider
			nearest_distance = distance
	if nearest == null:
		return false
	var health := nearest.get_node_or_null(^"Health") as Health
	if health == null or health.is_dead():
		return false
	var info := (
		DamageInfo
		. make(damage, damage_type, source if source != null else get_parent())
		. at(nearest.global_position + Vector3.UP * 0.9, -forward, forward)
		. pushing(default_knockback, default_stagger)
	)
	# the weapon's own numbers: its damage type, how hard it pushes and how loud it is
	if stats != null:
		info.type = stats.damage_type
		info.pushing(stats.knockback, stats.stagger)
	var struck := _spawn_hit_effect(world, origin, nearest)
	if struck != Vector3.ZERO:
		info.position = struck
	if health.apply_hit(info) <= 0.0:
		return false
	EnemyNoise.emit(
		get_tree(), origin, stats.noise_radius if stats != null else hit_noise_radius, info.source
	)
	return true


## Spawns the hit effect and returns the world point it struck (Vector3.ZERO when the ray missed the
## target's collider).
func _spawn_hit_effect(world: World3D, origin: Vector3, target: Node3D) -> Vector3:
	var target_point := target.global_position + Vector3.UP * 0.9
	var query := PhysicsRayQueryParameters3D.create(origin, target_point, DAMAGEABLE_MASK)
	var hit := world.direct_space_state.intersect_ray(query)
	var hit_position := target_point
	var hit_normal := (origin - target_point).normalized()
	if not hit.is_empty() and hit.get("collider") == target:
		hit_position = hit["position"]
		hit_normal = hit["normal"]
	DamageHitEffect.spawn(get_tree().current_scene, hit_position, hit_normal)
	return hit_position if (not hit.is_empty() and hit.get("collider") == target) else Vector3.ZERO

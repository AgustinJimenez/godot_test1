class_name EnemyProjectile
extends Node3D
## A lobbed blob (acid, spit) from a ranged enemy: it flies a ballistic arc, sweeps a ray along each
## step so it cannot tunnel through anything, and on
## reaching the world or the target it hurts the target (DamageInfo through Health.apply_hit, the
## player's hit() stagger) and splashes.

const WORLD_AND_PLAYER_MASK := 1 | 2

var velocity := Vector3.ZERO
var gravity := 12.0
var info: DamageInfo
var shooter: Node
var lifetime := 6.0
var splash_colour := Color(0.35, 0.65, 0.1)


static func launch(
	parent: Node,
	from: Vector3,
	aim_at: Vector3,
	speed: float,
	damage_info: DamageInfo,
	from_node: Node,
	arc_gravity: float = 12.0
) -> EnemyProjectile:
	var shot := EnemyProjectile.new()
	shot.info = damage_info
	shot.shooter = from_node
	shot.gravity = arc_gravity
	var mesh := MeshInstance3D.new()
	var sphere := SphereMesh.new()
	sphere.radius = 0.09
	sphere.height = 0.18
	var material := StandardMaterial3D.new()
	material.albedo_color = shot.splash_colour
	material.emission_enabled = true
	material.emission = shot.splash_colour
	material.emission_energy_multiplier = 1.6
	sphere.material = material
	mesh.mesh = sphere
	mesh.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	shot.add_child(mesh)
	parent.add_child(shot)
	shot.global_position = from
	shot.velocity = aim_velocity(from, aim_at, speed, arc_gravity)
	return shot


## The launch velocity that lands on `aim_at` at roughly `speed` (the lower arc; a straight line
## when out of range).
static func aim_velocity(from: Vector3, aim_at: Vector3, speed: float, g: float) -> Vector3:
	var to := aim_at - from
	var flat := Vector3(to.x, 0.0, to.z)
	var d := flat.length()
	if d < 0.01:
		return Vector3.UP * speed
	var h := to.y
	var s2 := speed * speed
	var disc := s2 * s2 - g * (g * d * d + 2.0 * h * s2)
	var angle := atan2(h, d) if disc < 0.0 else atan2(s2 - sqrt(disc), g * d)
	return flat.normalized() * (speed * cos(angle)) + Vector3.UP * (speed * sin(angle))


func _physics_process(delta: float) -> void:
	lifetime -= delta
	if lifetime <= 0.0:
		queue_free()
		return
	var from := global_position
	velocity.y -= gravity * delta
	var to := from + velocity * delta
	var query := PhysicsRayQueryParameters3D.create(from, to, WORLD_AND_PLAYER_MASK)
	if shooter is CollisionObject3D:
		query.exclude = [(shooter as CollisionObject3D).get_rid()]
	var hit := get_world_3d().direct_space_state.intersect_ray(query)
	if hit.is_empty():
		global_position = to
		return
	global_position = hit["position"]
	var collider := hit["collider"] as Node
	var health := collider.get_node_or_null(^"Health") as Health
	if health != null and info != null:
		var blow := info.duplicate_at(hit["position"], hit["normal"], velocity.normalized())
		if health.apply_hit(blow) > 0.0 and collider.has_method(&"hit"):
			collider.hit(velocity.normalized() * info.knockback * 78.0)
	BloodDecal.spawn(get_parent(), global_position, hit["normal"], 0.35, splash_colour, 0.3, 25.0)
	queue_free()

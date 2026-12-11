class_name ClimbRopeSwing
extends Node3D
## A rope to swing on (task 109): hangs `length` below this node (the anchor, in the group `rope_swing`). The climb takes hold of it with the action key when the hands are near its free end; the body then
## swings on it like a pendulum (`ClimbStatesNative.swing_*`): the forward / back keys pump it, the action key lets go with the swing's speed (up and out), crouch drops. The node turns with the swing so the rope
## is drawn where the hands are.

@export var length := 3.0
@export var thickness := 0.03
@export var color := Color(0.9, 0.76, 0.3) ## the rope's colour (a yellowish hemp)

var _pivot := Node3D.new()


func _ready() -> void:
	add_to_group(&"rope_swing")
	add_child(_pivot)
	var mesh := MeshInstance3D.new()
	var cylinder := CylinderMesh.new()
	cylinder.top_radius = thickness
	cylinder.bottom_radius = thickness
	cylinder.height = length
	mesh.mesh = cylinder
	var material := StandardMaterial3D.new()
	material.albedo_color = color
	material.roughness = 0.9
	mesh.material_override = material
	_pivot.add_child(mesh)
	mesh.position = Vector3(0.0, -length * 0.5, 0.0)


## The free end of the rope at rest.
func rest_tip() -> Vector3:
	return global_position + Vector3.DOWN * length


## The rope turned by `theta` along the horizontal direction `axis` (0 = hanging straight down).
func swing_to(axis: Vector3, theta: float) -> void:
	var flat := Vector3(axis.x, 0.0, axis.z).normalized()
	_pivot.global_basis = Basis(Vector3.UP.cross(flat), -theta) if absf(theta) > 0.0001 and flat.length() > 0.5 else Basis.IDENTITY

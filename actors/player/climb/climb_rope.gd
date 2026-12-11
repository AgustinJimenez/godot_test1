class_name ClimbRope
extends Node3D
## A rope (task 109): a thin vertical cylinder with a collider, hung from its origin down `length` m. The pole climb takes hold of anything thin and vertical; a radius under 5 cm plays the rope clip.

@export var length := 6.0
@export var radius := 0.03


func _ready() -> void:
	var body := StaticBody3D.new()
	body.collision_layer = 1
	var shape := CollisionShape3D.new()
	var cylinder := CylinderShape3D.new()
	cylinder.radius = radius
	cylinder.height = length
	shape.shape = cylinder
	body.add_child(shape)
	var mesh := MeshInstance3D.new()
	var cylinder_mesh := CylinderMesh.new()
	cylinder_mesh.top_radius = radius
	cylinder_mesh.bottom_radius = radius
	cylinder_mesh.height = length
	mesh.mesh = cylinder_mesh
	body.add_child(mesh)
	add_child(body)
	body.position = Vector3(0.0, -length * 0.5, 0.0)

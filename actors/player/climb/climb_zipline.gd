class_name ClimbZipline
extends Node3D
## A zipline (task 109): a taut line from this node to `end` (an offset in this node's space, normally down and away), drawn as a thin cylinder. The climb grabs it with the action key under it (group `zipline`)
## and rides to the far end. Two posts are not made: put the line between things that are there.

@export var end := Vector3(12.0, -2.0, 0.0)
@export var thickness := 0.02
var group := &"zipline" ## the group the climb finds the line in (`ClimbMonkeyBars` has its own)


func _ready() -> void:
	add_to_group(group)
	var length := end.length()
	var mesh := MeshInstance3D.new()
	var cylinder := CylinderMesh.new()
	cylinder.top_radius = thickness
	cylinder.bottom_radius = thickness
	cylinder.height = length
	mesh.mesh = cylinder
	add_child(mesh)
	mesh.position = end * 0.5
	mesh.basis = Basis(Quaternion(Vector3.UP, end.normalized()))


func start_point() -> Vector3:
	return global_position


func end_point() -> Vector3:
	return global_transform * end

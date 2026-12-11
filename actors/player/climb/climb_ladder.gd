class_name ClimbLadder
extends Node3D
## A ladder of the climb (task 109): two rails and rungs standing `depth` out of the wall, the rungs the holds (group `climb_hold`) the hands and feet of ClimbWall take, one after the other (hand over
## hand, foot over foot). Its +Z is the way out of the wall; put it on the wall face. `height` is the rails' length from the node's origin up.

@export var height := 5.0
@export var width := 0.5 ## m between the rails
@export var rung_spacing := 0.3
@export var depth := 0.12 ## m the rungs stand out of the wall
@export var first_rung := 0.3 ## m above the origin


func _ready() -> void:
	var rail_mesh := BoxMesh.new()
	rail_mesh.size = Vector3(0.05, height, 0.05)
	var rung_mesh := BoxMesh.new()
	rung_mesh.size = Vector3(width, 0.035, 0.035)
	for side in [-1.0, 1.0]:
		var rail := MeshInstance3D.new()
		rail.mesh = rail_mesh
		add_child(rail)
		rail.position = Vector3(side * width * 0.5, height * 0.5, depth)
	var y := first_rung
	while y < height - 0.1:
		var rung := MeshInstance3D.new()
		rung.mesh = rung_mesh
		rung.add_to_group(&"climb_hold")
		add_child(rung)
		rung.position = Vector3(0.0, y, depth)
		y += rung_spacing

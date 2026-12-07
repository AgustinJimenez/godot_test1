extends Node3D
## A stand-in enemy for the noise check: counts the noises it hears.

var heard := 0


func hear_noise(_position: Vector3, _radius: float, _source: Node) -> void:
	heard += 1

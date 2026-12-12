class_name ClimbPlaygroundPool
extends WorldSwim
## A pool for the playground (task 109): the player's swimming (`WorldSwim`: wading slows the walk, over a metre deep it floats and swims, jump rises, crouch dives, the swim clips play) with the water standing
## at `surface` inside the rectangle `area` (x, z) and nowhere else. No sea, no rivers: a basin for trying the swim and the dive.

var surface := 0.0
var area := Rect2()


func _water_level(player: Player) -> float:
	var at := Vector2(player.global_position.x, player.global_position.z)
	return surface if area.has_point(at) else -1.0e6


func _flow(_player: Player) -> Vector2:
	return Vector2.ZERO
